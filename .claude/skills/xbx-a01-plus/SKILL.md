---
name: xbx-a01-plus
description: How to drive the XREAL XBX A01+ AR glasses (USB 3318:0442) on Linux — SBS 3D display mode, off-axis stereo rendering, and reading the IMU (MCU bootstrap + heartbeat, packet format, axis mapping, calibration). Use before writing or debugging any code that renders to the glasses, reads head tracking, or touches /dev/hidraw for vendor 3318.
---

# XREAL XBX A01+ glasses

Everything below was measured on the user's own unit (calibrated 2026-06-09) on
NixOS/GNOME Wayland with an Intel Iris Xe (Alder Lake). Verified, working reference code is in
`reference/` next to this file (`imu.c`, `stereo.c`; behaviour and measurements in
`reference/README.md`). It has been ported to `src/xr/`, and that
copy is authoritative.

## 1. What the device is

- A **DisplayPort Alt-mode monitor** in glasses form plus a small **USB 2.0 Full Speed HID device**.
- It has a 3DoF **IMU** (gyro + accelerometer + magnetometer, ~1000 Hz). It does **not** have the
  "X1" chip of the XREAL One series: the host must do the head-tracking maths itself. No cameras
  (`RGB_camera` and `SLAM_camera` counts are 0), so **rotation only, no position**.
- USB: vendor `0x3318`, product `0x0442`, product string `"xbx a01+"`, three HID interfaces
  (`3-4:1.0`, `:1.1`, `:1.2` on this laptop), each with 64-byte interrupt IN/OUT endpoints at 1 ms.
  No USB audio and no USB network interface.
- Open-source support exists in wheaney's `XRLinuxDriver` / `nrealAirLinuxDriver` interface library
  (`hid_ids.c`: `0x0442 // XREAL XBX A01 Plus`); the MCU bootstrap was discovered by `taowen/ar-glass-lib`.

## 2. Display

| Mode | How | Resolution | Notes |
|---|---|---|---|
| 2D | default | 1920×1080 @ 60 or 120 Hz | EDID name `xbx a01+` |
| 3D (full SBS) | **manual toggle on the glasses** | **3840×1080 @ 60 Hz** | shows up as display `Nreal 105"` |

- Software cannot switch the mode on this model (`xreal_sbs_mode_supported` is false for xbx in
  XRLinuxDriver). Detect it instead: pick the display whose current mode is 3840×1080, else one whose
  name contains `xbx`, `xreal` or `nreal`; warn if it is not 3840×1080 ("is the glasses in 3D mode?").
- Full SBS: left half (x 0–1919) → left eye, right half → right eye, each 1920×1080 (16:9).
- Under GNOME the glasses output has scale 1.00 while the laptop panel is 1.67: always size the
  viewport from the window's **pixel** size (`SDL_GetWindowSizeInPixels`), never from logical size.
- Measured GPU headroom (Iris Xe, 3840×1080, 4× MSAA): a simple scene ~40 % GPU, a PBR model + 16k
  HDR sky ~87 % at a locked 60 fps. MSAA 4× costs ~20–25 % on its own.

## 3. Optics (from the factory calibration JSON, see §6)

- Per-eye FOV: **42.2° horizontal × 24.6° vertical** (from `k_left_display`: fx ≈ 2485, cx ≈ 965).
- Display centers are **64.6 mm** apart (`target_p_left_display` vs `target_p_right_display`); not
  adjustable. Virtual screen ≈ 105" at ≈ 3 m.
- A 32×18 distortion grid per eye exists (`display_distortion`) — not needed so far.

## 4. Stereo rendering rules

- Use **off-axis (asymmetric) frustums** per eye, not toed-in cameras. With screen distance `D`,
  half width `hw = D·tan(hfov/2)`, `hh = hw / aspect`, eye offset `ex = ±ipd/2`:
  `left = (−hw − ex)·n/D`, `right = (hw − ex)·n/D`, `bottom/top = ∓hh·n/D`.
  View matrix: `translate(−ex, 0, 0) · R_headᵀ` (eye offset is applied in head space, so stereo stays
  correct when the head rolls).
- Defaults that felt right: IPD 63 mm (user-adjustable; **never above the user's real IPD** — that
  forces eye divergence on distant content), screen distance 3 m, hfov 42.2°.
- Render FOV must equal the display FOV (42.2°) whenever head tracking is on; a wider render FOV makes
  head rotation and image rotation disagree (motion sickness).
- Content at infinity (sky, HDR environment): render with rotation only (direction lookup), no eye
  translation.
- Parallel cameras + horizontal image translation is an equivalent alternative to off-axis frustums
  (useful for renderers that cannot do asymmetric projection): shift each eye image by
  `±(ipd/2)·focal_px/D` pixels.

## 5. IMU protocol

All writes to hidraw are prefixed with a `0x00` report-ID byte (the device has no numbered reports; the
kernel strips it). Checksums are standard zlib **CRC32** (LE), computed over the bytes from the
`length` field to the end of the payload.

### Interfaces
- Interface **0** (`/dev/hidrawN`, `bInterfaceNumber == 0`): **MCU** (0xFD framing).
- Interface **1**: **IMU** (0xAA framing, Air-series protocol).
- Interface **2**: does not accept writes (timeouts) — leave it alone.
Find them via `/sys/class/hidraw/*/device/uevent` (`HID_ID=0003:00003318:00000442`) and
`/sys/class/hidraw/*/device/../bInterfaceNumber`; hidraw numbers change between plugs.

### Packet framing
```
MCU: FD | crc32 u32 | length u16 (=17+n) | timestamp u64 (0) | msgid u16 | reserved[5] | data[n]
IMU: AA | crc32 u32 | length u16 (=3+n)  | msgid u8 | data[n]
```

### Bring-up sequence (the part that took hours to find)
Without it, `START_IMU_DATA` is acknowledged (`19 00`) but **no data ever arrives**.
1. Drain the MCU fd.
2. MCU commands, each waiting for any `0xFD` reply (≤ 8 × 250 ms):
   `0x26`, `0x57`, `0x12 [01 00 00 00]`, `0x02 [01 00 00 00]`, `0x34`, `0x35`.
3. MCU `0x31` with ASCII `"3.1.1"` (SDK-version handshake — this is the gate).
4. Two MCU heartbeats `0x1A` with an 8-byte LE monotonic timestamp in ns, each acknowledged.
5. Start a thread that sends heartbeat `0x1A` **every 100 ms** for as long as the stream is needed.
   Never read the MCU fd from that thread; the main reader drains MCU acks.
6. IMU: `0x19 [00]` (stop), drain, `0x19 [01]` (start). Stop with `0x19 [00]` on exit.

Read-only IMU queries that also work: `0x1A` GET_STATIC_ID (answers `23 03 26 20`),
`0x14` GET_CAL_DATA_LENGTH (u32) and repeated `0x15` GET_NEXT_SEGMENT → calibration JSON (54 839 bytes).
Do **not** send other MCU message ids: the 0x3D–0x48 and 0x11xx ranges are firmware-update commands.

### IMU sample (64 bytes, signature `01 02`, ~990 Hz)
| Offset | Type | Field |
|---|---|---|
| 0 | u8[2] | signature `01 02` (`AA 53` = init packet, skip) |
| 2 | i16 | temperature raw → `raw / 132.48 + 25` °C |
| 4 | u64 | timestamp, ns |
| 12 | i16, i32 | gyro multiplier, divisor |
| 18 | i24 ×3 | gyro x, y, z → value·mul/div = **°/s** |
| 27 | i16, i32 | accel multiplier, divisor |
| 33 | i24 ×3 | accel x, y, z → value·mul/div = **g** |
| 42 | — | magnetometer (big-endian mul/div, odd 16-bit encoding; unused) |

### Axis mapping (verified with head turns)
Sensor → OpenGL head frame (X right, Y up, Z backwards; you look down −Z):
**`app = (−sensor.x, +sensor.z, +sensor.y)`**, the same mapping for gyro and accel.
At rest the accelerometer reads ≈ +1 g along app +Y. Positive app-X rotation = looking up,
positive app-Y = turning left. (An earlier guess `+x,+z,−y` had pitch and roll inverted.)

### Fusion that works
Mahony complementary filter on quaternions: integrate bias-corrected gyro (rad/s), pull the estimated
"up" (`R(q)ᵀ·(0,1,0)`) towards the normalised accelerometer when `|a|` ∈ [0.7, 1.3] g, gain `kp = 5`
for the first 2 s then `0.5`. Initial orientation: shortest arc from measured up to +Y.
Gyro bias: there is never a full second of stillness while worn — re-estimate from every 0.5 s window
where all axes stay within ±4 °/s of the current bias (first estimate taken directly, later ones mixed
in at 20 %). Mark the tracker ready ~0.3 s after start and auto-recenter then.
**Recenter = yaw + pitch** (keep roll gravity-aligned); users naturally look slightly down, so
yaw-only recentering leaves content too high. Yaw drifts slowly (no magnetometer fusion): offer a
recenter key.

## 6. Permissions

hidraw nodes are root-only by default. On the user's NixOS machines a udev rule (inline in each host
config of `~/Projects/nixos-config`) grants the logged-in seat user access:
```
SUBSYSTEM=="hidraw", ATTRS{idVendor}=="3318", TAG+="uaccess"
```
It must live in a rules file numbered **below 73** (`70-xreal.rules` via `services.udev.packages`);
`services.udev.extraRules` lands in `99-local.rules`, after `73-seat-late.rules`, and silently does
nothing for `uaccess`. Never run `nixos-rebuild switch` yourself.

## 7. Practical rules

- **One process at a time.** Only one program may run the bootstrap/heartbeat. If the user has an app
  running that uses the IMU, test with tracking disabled (`--no-imu`) or ask them to close it first.
  Stop only processes you started.
- Quick checks (no root needed once the udev rule is active):
  - `python3 .claude/skills/xbx-a01-plus/scripts/imu_stream.py 3` — live gyro/accel at ~990 Hz.
  - `python3 .claude/skills/xbx-a01-plus/scripts/imu_axes.py` — guided head-turn test that reports
    which sensor axis is yaw/pitch/roll (needs the user wearing the glasses).
- Verify rendering without the glasses on: render a frame to PNG (the reference code uses
  `STEREO_SCREENSHOT=path.png`) and inspect it; check that near objects are shifted right in the left
  eye image (crossed disparity).
- When the user reports a direction as wrong, trust the report over your own reasoning about signs.
