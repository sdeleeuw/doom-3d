#!/usr/bin/env python3
"""
Determines how the IMU axes of the glasses lie on your head.

You make three movements on command (turn, nod, tilt) and hold each one for a
moment. The script integrates the gyro and shows for each movement around which
sensor axis and in which direction you turned.

Usage:  python3 .claude/skills/xbx-a01-plus/scripts/imu_axes.py
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from imu_stream import Glasses  # noqa: E402

AXES = "xyz"


def countdown(msg, seconds=3):
    for i in range(seconds, 0, -1):
        print(f"\r  {msg} ... {i} ", end="", flush=True)
        time.sleep(1)
    print(f"\r  {msg} ... now!  ")


def collect(g, seconds):
    out = list(g.samples(seconds))
    if not out:
        raise RuntimeError("no samples received")
    return out


def integrate(samples):
    """Total rotation per axis in degrees (gyro is in °/s, timestamps in ns)."""
    ang = [0.0, 0.0, 0.0]
    for a, b in zip(samples, samples[1:]):
        dt = (b["t"] - a["t"]) / 1e9
        if 0 < dt < 0.05:
            for i in range(3):
                ang[i] += b["gyro"][i] * dt
    return ang


def mean_accel(samples):
    n = len(samples)
    return [sum(s["accel"][i] for s in samples) / n for i in range(3)]


def dominant(v):
    i = max(range(3), key=lambda k: abs(v[k]))
    return f"{'+' if v[i] >= 0 else '-'}{AXES[i]}", v[i]


def main():
    g = Glasses(verbose=False)
    results = {}
    try:
        print("\nPut the glasses on and look straight ahead.\n")
        countdown("Hold still", 3)
        rest = collect(g, 2.0)
        bias = [sum(s["gyro"][i] for s in rest) / len(rest) for i in range(3)]
        grav = mean_accel(rest)
        print(f"    gravity (g): {grav[0]:+.2f} {grav[1]:+.2f} {grav[2]:+.2f}"
              f"   gyro-bias (°/s): {bias[0]:+.2f} {bias[1]:+.2f} {bias[2]:+.2f}\n")

        moves = [
            ("yaw_left", "Turn your head ~45° to the LEFT and hold"),
            ("pitch_up", "Look ~30° UP and hold"),
            ("roll_right", "Tilt your head to the RIGHT (ear towards shoulder) and hold"),
        ]
        for key, msg in moves:
            countdown(msg, 3)
            s = collect(g, 2.5)
            for x in s:
                x["gyro"] = [x["gyro"][i] - bias[i] for i in range(3)]
            ang = integrate(s)
            results[key] = ang
            ax, val = dominant(ang)
            print(f"    rotated (°): x {ang[0]:+6.1f}  y {ang[1]:+6.1f}  z {ang[2]:+6.1f}  -> {key} = {ax}")
            countdown("Back to straight ahead", 2)
            collect(g, 1.0)
            print()
    finally:
        g.close()

    print("Summary (paste this back):")
    print(f"  gravity_at_rest = {[round(v, 3) for v in grav]}")
    for key, ang in results.items():
        ax, val = dominant(ang)
        print(f"  {key:10s} = {ax}  ({val:+.1f}°, other {[round(v, 1) for v in ang]})")


if __name__ == "__main__":
    main()
