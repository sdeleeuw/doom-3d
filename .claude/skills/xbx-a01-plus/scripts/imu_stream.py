#!/usr/bin/env python3
"""
Leest de IMU (gyro/accelerometer/magnetometer) van een XREAL XBX A01+ (3318:0442) uit.

Volgt exact de open-path van wheaney's xrealInterfaceLibrary (mcu_hid.c / imu_hid.c),
bootstrap oorspronkelijk ontdekt door taowen/ar-glass-lib:
  MCU (USB-interface 0): bootstrap 0x26, 0x57, 0x12(1), 0x02(1), 0x34, 0x35,
                         SDK-versie 0x31 "3.1.1", daarna elke 100 ms heartbeat 0x1A.
  IMU (USB-interface 1): 0x19 stop, 0x19 start -> 64-byte pakketten met signature 01 02.

Gebruik:  python3 .claude/skills/xbx-a01-plus/scripts/imu_stream.py [seconden]
"""
import glob
import os
import select
import struct
import sys
import threading
import time
import zlib

VENDOR, PRODUCT = "00003318", "00000442"
MCU_IFACE, IMU_IFACE = 0, 1
HEARTBEAT_S = 0.100


def find_hidraw():
    out = {}
    for dev in glob.glob("/sys/class/hidraw/hidraw*"):
        try:
            uevent = open(os.path.join(dev, "device/uevent")).read()
        except OSError:
            continue
        if f"HID_ID=0003:{VENDOR}:{PRODUCT}" not in uevent:
            continue
        intf = os.path.realpath(os.path.join(dev, "device/.."))
        num = int(open(os.path.join(intf, "bInterfaceNumber")).read(), 16)
        out[num] = "/dev/" + os.path.basename(dev)
    return out


# ---------- framing ----------

def mcu_packet(msgid, data=b""):
    # head 0xFD | crc32 | length(=17+len) | timestamp u64 | msgid u16 | reserved[5] | data
    body = struct.pack("<HQH5x", 17 + len(data), 0, msgid) + data
    return b"\xfd" + struct.pack("<I", zlib.crc32(body)) + body


def imu_packet(msgid, data=b""):
    body = struct.pack("<HB", 3 + len(data), msgid) + data
    return b"\xaa" + struct.pack("<I", zlib.crc32(body)) + body


def write(fd, pkt):
    os.write(fd, b"\x00" + pkt)  # 0 = geen report-ID


def read_one(fd, timeout):
    if select.select([fd], [], [], timeout)[0]:
        return os.read(fd, 64)
    return None


def mcu_command(fd, msgid, data=b"", attempts=8, timeout=0.25):
    """Stuur bootstrapcommando en wacht op een willekeurig 0xFD-antwoord."""
    write(fd, mcu_packet(msgid, data))
    for _ in range(attempts):
        p = read_one(fd, timeout)
        if p and p[0] == 0xFD:
            return p
    raise RuntimeError(f"MCU gaf geen antwoord op 0x{msgid:02x}")


def imu_command(fd, msgid, data=b"", timeout=0.5):
    write(fd, imu_packet(msgid, data))
    end = time.monotonic() + timeout
    while (left := end - time.monotonic()) > 0:
        p = read_one(fd, left)
        if p and p[0] == 0xAA and p[7] == msgid:
            return p
    return None


def heartbeat_payload():
    return struct.pack("<Q", time.monotonic_ns())


# ---------- IMU-pakket decoderen (64 bytes) ----------

def s24(b):
    return int.from_bytes(b, "little", signed=True)


def decode(p):
    if len(p) != 64 or p[0] != 0x01 or p[1] != 0x02:
        return None
    temp_raw, ts = struct.unpack_from("<hQ", p, 2)
    gm, gd = struct.unpack_from("<hi", p, 12)
    g = [s24(p[18 + 3 * i: 21 + 3 * i]) * gm / gd for i in range(3)]
    am, ad = struct.unpack_from("<hi", p, 27)
    a = [s24(p[33 + 3 * i: 36 + 3 * i]) * am / ad for i in range(3)]
    return {"t": ts, "temp": temp_raw / 132.48 + 25.0, "gyro": g, "accel": a}


class Glasses:
    """Verbinding met de bril: MCU-bootstrap + heartbeat-thread + IMU-stream."""

    def __init__(self, verbose=True):
        devs = find_hidraw()
        if MCU_IFACE not in devs or IMU_IFACE not in devs:
            raise RuntimeError(f"XBX A01+ niet gevonden (gevonden interfaces: {devs})")
        self.mcu = os.open(devs[MCU_IFACE], os.O_RDWR)
        self.imu = os.open(devs[IMU_IFACE], os.O_RDWR)
        self._stop = threading.Event()
        self._hb = threading.Thread(target=self._heartbeat_loop, daemon=True)
        log = print if verbose else (lambda *a, **k: None)
        log(f"MCU = {devs[MCU_IFACE]}, IMU = {devs[IMU_IFACE]}")
        try:
            while read_one(self.mcu, 0):  # oude data weggooien
                pass
            one = struct.pack("<I", 1)
            for msgid, data in [(0x26, b""), (0x57, b""), (0x12, one), (0x02, one), (0x34, b""), (0x35, b"")]:
                r = mcu_command(self.mcu, msgid, data)
                log(f"  MCU 0x{msgid:02x} -> ok ({len(r)} bytes)")
            mcu_command(self.mcu, 0x31, b"3.1.1")
            log("  MCU SDK-versie-handshake -> ok")
            for _ in range(2):
                mcu_command(self.mcu, 0x1A, heartbeat_payload())
            log("  MCU heartbeats -> ok, heartbeat-thread start")
            self._hb.start()

            imu_command(self.imu, 0x19, b"\x00")
            while read_one(self.imu, 0.01):
                pass
            r = imu_command(self.imu, 0x19, b"\x01")
            log(f"  IMU start -> {'ok' if r else 'geen antwoord'}")
        except BaseException:
            self.close()
            raise

    def _heartbeat_loop(self):
        while not self._stop.is_set():
            try:
                write(self.mcu, mcu_packet(0x1A, heartbeat_payload()))
            except OSError:
                pass
            self._stop.wait(HEARTBEAT_S)

    def samples(self, seconds):
        """Levert gedecodeerde IMU-samples gedurende `seconds` seconden."""
        end = time.monotonic() + seconds
        while (left := end - time.monotonic()) > 0:
            r, _, _ = select.select([self.imu, self.mcu], [], [], min(left, 0.2))
            if self.mcu in r:
                os.read(self.mcu, 64)  # heartbeat-acks weggooien
            if self.imu in r:
                s = decode(os.read(self.imu, 64))
                if s:
                    yield s

    def close(self):
        try:
            imu_command(self.imu, 0x19, b"\x00", timeout=0.2)
        except OSError:
            pass
        self._stop.set()
        if self._hb.is_alive():
            self._hb.join()
        os.close(self.imu)
        os.close(self.mcu)


def main():
    seconds = float(sys.argv[1]) if len(sys.argv) > 1 else 10.0
    try:
        g = Glasses()
    except RuntimeError as e:
        print("Fout:", e)
        return
    try:
        print(f"\n{seconds:.0f} s lezen, beweeg de bril ...\n")
        n = 0
        t0 = time.monotonic()
        next_print = 0.0
        for s in g.samples(seconds):
            n += 1
            now = time.monotonic()
            if now >= next_print:
                next_print = now + 0.1
                gy, a = s["gyro"], s["accel"]  # gyro al in °/s, accel in g
                print(f"\r  {n / (now - t0):6.0f} Hz | gyro °/s {gy[0]:+7.1f} {gy[1]:+7.1f} {gy[2]:+7.1f}"
                      f" | accel g {a[0]:+5.2f} {a[1]:+5.2f} {a[2]:+5.2f} | {s['temp']:4.1f}°C",
                      end="", flush=True)
        print(f"\n\n{n} IMU-samples in {seconds:.0f} s ontvangen.")
    finally:
        g.close()


if __name__ == "__main__":
    main()
