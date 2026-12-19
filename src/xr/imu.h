/*
 * Ported from .claude/skills/xbx-a01-plus/reference/ (tested on the XBX A01+).
 *
 * Head tracking for the XREAL XBX A01+ (3318:0442) via hidraw.
 *
 * Does the MCU bootstrap + heartbeat (interface 0), starts the IMU stream
 * (interface 1) and runs sensor fusion (gyro + accelerometer, Mahony filter)
 * in a background thread.
 *
 * App coordinate system (OpenGL): X right, Y up, Z backwards (you look along -Z).
 */
#pragma once
#include <stdbool.h>

typedef struct Imu Imu;

/* Axis mapping sensor -> app, e.g. "-x,+z,+y": app-X = -sensor-x, app-Y = +sensor-z,
 * app-Z = +sensor-y. NULL = default. Returns NULL if the glasses are not found
 * or the handshake fails (the reason is printed to stderr). */
Imu *imu_open(const char *axes);
void imu_close(Imu *imu);

/* false once the glasses have gone; the Imu must still be closed. */
bool imu_alive(Imu *imu);
/* Whether the glasses are connected, without opening anything. */
bool imu_present(void);

/* Head orientation as quaternion {w, x, y, z} (head -> world),
 * relative to the last recenter. */
void imu_get_orientation(Imu *imu, float q[4]);
/* Same, plus the number of recenters applied so far (read atomically with q), so a caller that
 * integrates head motion can tell a recenter jump from real motion. */
void imu_get_pose(Imu *imu, float q[4], unsigned *recenters);

/* The current view direction (left/right and up/down) becomes "straight ahead". */
void imu_recenter(Imu *imu);

/* true once the orientation is usable (~0.3 s after start). */
bool imu_ready(Imu *imu);
