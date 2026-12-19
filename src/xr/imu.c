/*
 * Ported from .claude/skills/xbx-a01-plus/reference/ (tested on the XBX A01+). Two changes: the
 * reader thread stops when the glasses are unplugged instead of spinning on POLLHUP, and a second
 * process gets no IMU (flock) instead of re-bootstrapping and later switching off the first one's.
 * Addition: imu_get_pose, which also returns a recenter counter.
 *
 * Head tracking for the XREAL XBX A01+, see imu.h.
 *
 * The protocol follows wheaney's xrealInterfaceLibrary (mcu_hid.c / imu_hid.c);
 * the MCU bootstrap was originally discovered by taowen/ar-glass-lib.
 */
#define _GNU_SOURCE
#include "imu.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <time.h>
#include <unistd.h>

#define VENDOR_ID 0x3318
#define PRODUCT_ID 0x0442
#define MCU_IFACE 0
#define IMU_IFACE 1
#define HEARTBEAT_MS 100

/* Default axis mapping; see imu_open(). */
#define DEFAULT_AXES "-x,+z,+y"  /* XBX A01+: determined with a look test (left/right, up/down) */

struct Imu {
    int mcu, imu;
    pthread_t hb_thread, rd_thread;
    volatile bool running;

    int axis_src[3];   /* app axis i = axis_sign[i] * sensor[axis_src[i]] */
    float axis_sign[3];

    pthread_mutex_t lock;
    float q[4];        /* fused orientation (head -> world) */
    float q_ref[4];    /* recenter reference (yaw + pitch) */
    bool ready;
    bool gone;
    bool want_recenter;
    unsigned recenters; /* recenters applied so far */
};

/* ---------- CRC32 (zlib) ---------- */

static uint32_t crc_table[256];

static void crc_init(void) {
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_table[i] = c;
    }
}

static uint32_t crc32(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    while (n--) c = crc_table[(c ^ *p++) & 0xFF] ^ (c >> 8);
    return ~c;
}

static void put16(uint8_t *p, uint16_t v) { p[0] = v; p[1] = v >> 8; }
static void put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = v >> (8 * i); }
static void put64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = v >> (8 * i); }

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

/* ---------- packets ---------- */

/* MCU: [0 report-id] FD | crc32 | len(17+n) | ts u64 | msgid u16 | reserved[5] | data */
static bool mcu_send(int fd, uint16_t msgid, const uint8_t *data, int n) {
    uint8_t b[1 + 22 + 42] = {0};
    uint8_t *p = b + 1;
    p[0] = 0xFD;
    put16(p + 5, 17 + n);
    put64(p + 7, 0);
    put16(p + 15, msgid);
    if (n) memcpy(p + 22, data, n);
    put32(p + 1, crc32(p + 5, 17 + n));
    return write(fd, b, 1 + 22 + n) == 1 + 22 + n;
}

/* IMU: [0 report-id] AA | crc32 | len(3+n) | msgid u8 | data */
static bool imu_send(int fd, uint8_t msgid, const uint8_t *data, int n) {
    uint8_t b[1 + 8 + 56] = {0};
    uint8_t *p = b + 1;
    p[0] = 0xAA;
    put16(p + 5, 3 + n);
    p[7] = msgid;
    if (n) memcpy(p + 8, data, n);
    put32(p + 1, crc32(p + 5, 3 + n));
    return write(fd, b, 1 + 8 + n) == 1 + 8 + n;
}

static int read_timeout(int fd, uint8_t *buf, int timeout_ms) {
    struct pollfd pfd = {.fd = fd, .events = POLLIN};
    int r = poll(&pfd, 1, timeout_ms);
    if (r <= 0) return r;
    return (int)read(fd, buf, 64);
}

static bool mcu_command(int fd, uint16_t msgid, const uint8_t *data, int n) {
    if (!mcu_send(fd, msgid, data, n)) return false;
    uint8_t buf[64];
    for (int i = 0; i < 8; i++) {
        int r = read_timeout(fd, buf, 250);
        if (r < 0) return false;
        if (r > 0 && buf[0] == 0xFD) return true;
    }
    return false;
}

static bool imu_command(int fd, uint8_t msgid, const uint8_t *data, int n) {
    if (!imu_send(fd, msgid, data, n)) return false;
    uint8_t buf[64];
    uint64_t end = now_ns() + 500000000ull;
    while (now_ns() < end) {
        int r = read_timeout(fd, buf, 50);
        if (r < 0) return false;
        if (r >= 8 && buf[0] == 0xAA && buf[7] == msgid) return true;
    }
    return false;
}

static void heartbeat(int fd) {
    uint8_t ts[8];
    put64(ts, now_ns());
    mcu_send(fd, 0x1A, ts, 8);
}

/* ---------- device discovery ---------- */

static bool read_file(const char *path, char *out, size_t n) {
    FILE *f = fopen(path, "r");
    if (!f) return false;
    size_t r = fread(out, 1, n - 1, f);
    out[r] = 0;
    fclose(f);
    return true;
}

static bool find_hidraw(int iface, char *out, size_t n) {
    DIR *d = opendir("/sys/class/hidraw");
    if (!d) return false;
    struct dirent *e;
    char want[64], path[PATH_MAX], buf[4096];
    snprintf(want, sizeof want, "HID_ID=0003:%08X:%08X", VENDOR_ID, PRODUCT_ID);
    bool found = false;
    while (!found && (e = readdir(d))) {
        if (strncmp(e->d_name, "hidraw", 6)) continue;
        snprintf(path, sizeof path, "/sys/class/hidraw/%s/device/uevent", e->d_name);
        if (!read_file(path, buf, sizeof buf) || !strstr(buf, want)) continue;
        snprintf(path, sizeof path, "/sys/class/hidraw/%s/device/../bInterfaceNumber", e->d_name);
        if (!read_file(path, buf, sizeof buf) || (int)strtol(buf, NULL, 16) != iface) continue;
        snprintf(out, n, "/dev/%s", e->d_name);
        found = true;
    }
    closedir(d);
    return found;
}

/* ---------- quaternions ---------- */

static void q_mul(const float a[4], const float b[4], float o[4]) {
    float r[4] = {
        a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3],
        a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2],
        a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1],
        a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0],
    };
    memcpy(o, r, sizeof r);
}

static void q_normalize(float q[4]) {
    float n = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int i = 0; i < 4; i++) q[i] /= n;
}

/* v' = q v q* */
static void q_rotate(const float q[4], const float v[3], float o[3]) {
    const float *u = q + 1;
    float t[3] = {2 * (u[1] * v[2] - u[2] * v[1]), 2 * (u[2] * v[0] - u[0] * v[2]), 2 * (u[0] * v[1] - u[1] * v[0])};
    o[0] = v[0] + q[0] * t[0] + (u[1] * t[2] - u[2] * t[1]);
    o[1] = v[1] + q[0] * t[1] + (u[2] * t[0] - u[0] * t[2]);
    o[2] = v[2] + q[0] * t[2] + (u[0] * t[1] - u[1] * t[0]);
}

/* View direction of q (yaw + pitch, without roll) as a quaternion: yaw about Y, then pitch about X.
 * This way tilt (roll) stays relative to gravity. */
static void q_heading(const float q[4], float o[4]) {
    const float fwd[3] = {0, 0, -1};
    float f[3];
    q_rotate(q, fwd, f);
    float yaw = atan2f(-f[0], -f[2]);
    float pitch = asinf(fmaxf(-1.0f, fminf(1.0f, f[1])));
    float qy[4] = {cosf(yaw / 2), 0, sinf(yaw / 2), 0};
    float qp[4] = {cosf(pitch / 2), sinf(pitch / 2), 0, 0};
    q_mul(qy, qp, o);
}

/* ---------- IMU decoding ---------- */

static int32_t s24(const uint8_t *p) {
    int32_t v = p[0] | (p[1] << 8) | (p[2] << 16);
    return (v & 0x800000) ? v | ~0xFFFFFF : v;
}
static int16_t s16(const uint8_t *p) { return (int16_t)(p[0] | (p[1] << 8)); }
static int32_t s32(const uint8_t *p) { return (int32_t)(p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24)); }

/* gyro in °/s, accel in g, ts in ns */
static bool decode(const uint8_t *p, int n, float g[3], float a[3], uint64_t *ts) {
    if (n != 64 || p[0] != 0x01 || p[1] != 0x02) return false;
    *ts = 0;
    for (int i = 0; i < 8; i++) *ts |= (uint64_t)p[4 + i] << (8 * i);
    float gm = s16(p + 12), gd = s32(p + 14);
    float am = s16(p + 27), ad = s32(p + 29);
    if (gd == 0 || ad == 0) return false;
    for (int i = 0; i < 3; i++) {
        g[i] = s24(p + 18 + 3 * i) * gm / gd;
        a[i] = s24(p + 33 + 3 * i) * am / ad;
    }
    return true;
}

/* ---------- threads ---------- */

static void *heartbeat_thread(void *arg) {
    Imu *m = arg;
    while (m->running) {
        heartbeat(m->mcu);
        struct timespec ts = {0, HEARTBEAT_MS * 1000000L};
        nanosleep(&ts, NULL);
    }
    return NULL;
}

static void *reader_thread(void *arg) {
    Imu *m = arg;
    struct pollfd pfd[2] = {{.fd = m->imu, .events = POLLIN}, {.fd = m->mcu, .events = POLLIN}};
    uint8_t buf[64];

    float q[4] = {1, 0, 0, 0};
    float bias[3] = {0}, bias_acc[3] = {0};
    int bias_n = 0;
    bool have_bias = false, have_q = false;
    uint64_t last_ts = 0, t_start = 0;

    while (m->running) {
        if (poll(pfd, 2, 200) <= 0) continue;
        if ((pfd[0].revents | pfd[1].revents) & (POLLHUP | POLLERR | POLLNVAL)) {
            fprintf(stderr, "IMU: device gone, head tracking stopped\n");
            pthread_mutex_lock(&m->lock);
            m->ready = false;
            m->gone = true;
            pthread_mutex_unlock(&m->lock);
            break;
        }
        if (pfd[1].revents & POLLIN) (void)!read(m->mcu, buf, sizeof buf); /* heartbeat acks */
        if (!(pfd[0].revents & POLLIN)) continue;
        int n = (int)read(m->imu, buf, sizeof buf);
        float gs[3], as[3];
        uint64_t ts;
        if (!decode(buf, n, gs, as, &ts)) continue;

        /* sensor -> app axes */
        float g[3], a[3];
        for (int i = 0; i < 3; i++) {
            g[i] = m->axis_sign[i] * gs[m->axis_src[i]];
            a[i] = m->axis_sign[i] * as[m->axis_src[i]];
        }

        if (!t_start) t_start = ts;

        /* Gyro bias: re-estimate after every 0.5 s of (near) stillness. The first time take it
         * over directly, then blend slowly so slow head movements have little influence. */
        if (fabsf(g[0] - bias[0]) > 4 || fabsf(g[1] - bias[1]) > 4 || fabsf(g[2] - bias[2]) > 4) {
            bias_n = 0;
            bias_acc[0] = bias_acc[1] = bias_acc[2] = 0;
        } else {
            for (int i = 0; i < 3; i++) bias_acc[i] += g[i];
            if (++bias_n >= 500) {
                float mix = have_bias ? 0.2f : 1.0f;
                for (int i = 0; i < 3; i++) bias[i] += mix * (bias_acc[i] / bias_n - bias[i]);
                if (!have_bias) fprintf(stderr, "IMU: gyro bias %.2f %.2f %.2f °/s\n", bias[0], bias[1], bias[2]);
                have_bias = true;
                bias_n = 0;
                bias_acc[0] = bias_acc[1] = bias_acc[2] = 0;
            }
        }

        float an = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);

        /* Initial orientation: shortest rotation from measured "up" to world Y. */
        if (!have_q) {
            if (an < 0.5f) continue;
            float u[3] = {a[0] / an, a[1] / an, a[2] / an};
            float w = 1.0f + u[1]; /* dot(u, Y) */
            float c[3] = {-u[2], 0, u[0]}; /* cross(u, Y) */
            q[0] = w; q[1] = c[0]; q[2] = c[1]; q[3] = c[2];
            if (w < 1e-6f) { q[0] = 0; q[1] = 1; q[2] = 0; q[3] = 0; }
            q_normalize(q);
            have_q = true;
            last_ts = ts;
            continue;
        }

        float dt = (float)(ts - last_ts) * 1e-9f;
        last_ts = ts;
        if (dt <= 0 || dt > 0.05f) continue;

        const float d2r = (float)M_PI / 180.0f;
        float w[3] = {(g[0] - bias[0]) * d2r, (g[1] - bias[1]) * d2r, (g[2] - bias[2]) * d2r};

        /* Mahony: pull the estimated "up" toward the measured gravity. */
        if (an > 0.7f && an < 1.3f) {
            float qc[4] = {q[0], -q[1], -q[2], -q[3]};
            const float up[3] = {0, 1, 0};
            float v[3];
            q_rotate(qc, up, v);
            float u[3] = {a[0] / an, a[1] / an, a[2] / an};
            float e[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
            float kp = (ts - t_start < 2000000000ull) ? 5.0f : 0.5f;
            for (int i = 0; i < 3; i++) w[i] += kp * e[i];
        }

        float wq[4] = {0, w[0], w[1], w[2]}, dq[4];
        q_mul(q, wq, dq);
        for (int i = 0; i < 4; i++) q[i] += 0.5f * dq[i] * dt;
        q_normalize(q);

        pthread_mutex_lock(&m->lock);
        memcpy(m->q, q, sizeof q);
        /* After 0.3 s the filter has found the tilt: usable, and recenter once. */
        if (!m->ready && ts - t_start > 300000000ull) { m->ready = true; m->want_recenter = true; }
        if (m->want_recenter) { q_heading(q, m->q_ref); m->want_recenter = false; m->recenters++; }
        pthread_mutex_unlock(&m->lock);
    }
    return NULL;
}

/* ---------- public API ---------- */

static bool parse_axes(Imu *m, const char *s) {
    for (int i = 0; i < 3; i++) {
        while (*s == ' ' || *s == ',') s++;
        if (*s != '+' && *s != '-') return false;
        m->axis_sign[i] = *s == '-' ? -1.0f : 1.0f;
        s++;
        if (*s < 'x' || *s > 'z') return false;
        m->axis_src[i] = *s - 'x';
        s++;
    }
    return true;
}

Imu *imu_open(const char *axes) {
    char mcu_path[300], imu_path[300];
    if (!find_hidraw(MCU_IFACE, mcu_path, sizeof mcu_path) || !find_hidraw(IMU_IFACE, imu_path, sizeof imu_path)) {
        fprintf(stderr, "IMU: XBX A01+ (3318:0442) not found, no head tracking\n");
        return NULL;
    }

    Imu *m = calloc(1, sizeof *m);
    if (!parse_axes(m, axes ? axes : DEFAULT_AXES)) {
        fprintf(stderr, "IMU: invalid axis mapping '%s' (expected e.g. \"-x,+z,+y\")\n", axes);
        free(m);
        return NULL;
    }
    m->q[0] = m->q_ref[0] = 1;
    pthread_mutex_init(&m->lock, NULL);
    crc_init();

    m->mcu = open(mcu_path, O_RDWR);
    m->imu = open(imu_path, O_RDWR);
    if (m->mcu < 0 || m->imu < 0) {
        fprintf(stderr, "IMU: failed to open %s/%s: %s (udev rule active?)\n", mcu_path, imu_path, strerror(errno));
        goto fail;
    }
    if (flock(m->mcu, LOCK_EX | LOCK_NB) != 0) {
        fprintf(stderr, "IMU: in use by another program, no head tracking\n");
        goto fail;
    }

    uint8_t buf[64];
    while (read_timeout(m->mcu, buf, 0) > 0) {}

    static const uint8_t one[4] = {1, 0, 0, 0};
    static const struct { uint16_t id; const uint8_t *d; int n; } boot[] = {
        {0x26, NULL, 0}, {0x57, NULL, 0}, {0x12, one, 4}, {0x02, one, 4}, {0x34, NULL, 0}, {0x35, NULL, 0},
    };
    for (size_t i = 0; i < sizeof boot / sizeof boot[0]; i++) {
        if (!mcu_command(m->mcu, boot[i].id, boot[i].d, boot[i].n)) {
            fprintf(stderr, "IMU: MCU bootstrap 0x%02x failed\n", boot[i].id);
            goto fail;
        }
    }
    if (!mcu_command(m->mcu, 0x31, (const uint8_t *)"3.1.1", 5)) {
        fprintf(stderr, "IMU: SDK handshake failed\n");
        goto fail;
    }
    for (int i = 0; i < 2; i++) {
        uint8_t ts[8];
        put64(ts, now_ns());
        if (!mcu_command(m->mcu, 0x1A, ts, 8)) {
            fprintf(stderr, "IMU: first heartbeat failed\n");
            goto fail;
        }
    }

    m->running = true;
    pthread_create(&m->hb_thread, NULL, heartbeat_thread, m);

    static const uint8_t off = 0, on = 1;
    imu_command(m->imu, 0x19, &off, 1);
    while (read_timeout(m->imu, buf, 10) > 0) {}
    if (!imu_command(m->imu, 0x19, &on, 1)) {
        fprintf(stderr, "IMU: failed to start stream\n");
        m->running = false;
        pthread_join(m->hb_thread, NULL);
        goto fail;
    }

    pthread_create(&m->rd_thread, NULL, reader_thread, m);
    fprintf(stderr, "IMU: head tracking active (%s, %s). The gyro calibrates itself during short moments of stillness.\n", mcu_path, imu_path);
    return m;

fail:
    if (m->mcu >= 0) close(m->mcu);
    if (m->imu >= 0) close(m->imu);
    free(m);
    return NULL;
}

void imu_close(Imu *m) {
    if (!m) return;
    m->running = false;
    pthread_join(m->rd_thread, NULL);
    pthread_join(m->hb_thread, NULL);
    static const uint8_t off = 0;
    imu_send(m->imu, 0x19, &off, 1);
    close(m->imu);
    close(m->mcu);
    free(m);
}

bool imu_alive(Imu *m) {
    pthread_mutex_lock(&m->lock);
    bool gone = m->gone;
    pthread_mutex_unlock(&m->lock);
    return !gone;
}

bool imu_present(void) {
    char path[300];
    return find_hidraw(MCU_IFACE, path, sizeof path) && find_hidraw(IMU_IFACE, path, sizeof path);
}

void imu_get_orientation(Imu *m, float out[4]) {
    imu_get_pose(m, out, NULL);
}

void imu_get_pose(Imu *m, float out[4], unsigned *recenters) {
    pthread_mutex_lock(&m->lock);
    float ref_c[4] = {m->q_ref[0], -m->q_ref[1], -m->q_ref[2], -m->q_ref[3]};
    q_mul(ref_c, m->q, out);
    if (recenters) *recenters = m->recenters;
    pthread_mutex_unlock(&m->lock);
}

void imu_recenter(Imu *m) {
    pthread_mutex_lock(&m->lock);
    m->want_recenter = true;
    pthread_mutex_unlock(&m->lock);
}

bool imu_ready(Imu *m) {
    pthread_mutex_lock(&m->lock);
    bool r = m->ready;
    pthread_mutex_unlock(&m->lock);
    return r;
}
