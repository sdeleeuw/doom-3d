# Reference implementation

Working C code for these glasses, taken from an earlier prototype (two small stereo demos: coloured
cubes, and a PBR model in an HDR environment). It is tested on the XBX A01+ on this laptop
(Intel Iris Xe, Mesa, Wayland, SDL 3.4, GLES 3.2). Port from here into `src/xr/` (task 02.1); do not
build this directory as-is.

| File | What it does |
|---|---|
| `imu.c`, `imu.h` | MCU bootstrap and heartbeat thread, IMU stream reader thread, Mahony fusion, continuous gyro-bias estimate, recenter. Public API: `imu_open(axes)`, `imu_get_orientation(q)`, `imu_recenter`, `imu_ready`, `imu_close`. |
| `stereo.c`, `stereo.h` | A small framework with its own main loop (`stereo_run` + callbacks): display selection, fullscreen window, GLES context, per-eye off-axis projection, default keys, screenshot and stats. DOOM has its own loop, so port the pieces, not the framework. |
| `mat4.h` | Column-major 4×4 helpers: multiply, translate, frustum, from quaternion. |
| `gl_util.c`, `gl_util.h` | Shader compile/link with error output, extension check. |

Protocol and conventions behind the code are in `../SKILL.md`.

## Behaviour of `stereo.c`

- **Display choice**: `--display N` wins; otherwise the first display with mode 3840×1080, then the
  first whose name contains `xbx`, `xreal` or `nreal` (the glasses report `Nreal 105"` in 3D mode),
  otherwise the primary display. It warns when the chosen display is not 3840×1080 ("are the
  glasses in 3D mode?").
- **Per-eye projection** (eye `i`, `ex = ∓ipd/2`, screen at distance `dist`, `half_w = dist ·
  tan(hfov/2)`, `half_h = half_w / aspect`, `k = znear / dist`):
  frustum `l = (−half_w − ex)·k`, `r = (half_w − ex)·k`, `b = −half_h·k`, `t = half_h·k`;
  `view = translate(−ex, 0, 0) · R_headᵀ`; eye position = `R_head · (ex, 0, 0)`.
  `znear` 0.05 m, `zfar` 200 m. Mono sets `ex = 0`; swap exchanges the viewports.
- **Defaults**: IPD 63 mm, screen distance 3 m, horizontal FOV 42.2° per eye, MSAA 4×, tracking on.
- **Keys**: Esc/Q quit · Left/Right IPD ∓1 mm · PgUp/PgDn (and Up/Down unless the demo uses them)
  screen distance ±0.25 m · S swap eyes · M mono · Space pause · R recenter · T tracking on/off ·
  F fullscreen.
- **Options**: `--display N --windowed --ipd MM --dist M --fov DEG --no-imu --imu-axes S --msaa N`.
- **Environment**: `STEREO_SCREENSHOT=path.png` writes frame 60 as PNG (needs `stb_image_write`) and
  exits, so agents can check output without the glasses. `STEREO_STATS=1` prints fps and the slowest
  frame every 2 s.

## Measurements (3840×1080 @ 60 Hz fullscreen, Iris Xe)

All runs held 60 fps.

| Scene | GPU busy |
|---|---|
| PBR helmet + 16k HDR background, MSAA 4× | 87% (906 MB GPU memory, ~9% of one CPU core, ~130 MB RSS) |
| same, 2k background | 86% |
| same, MSAA off | 63% |
| HDR background only | 55% |
| simple test scene (a few cubes, floor grid, pillars), MSAA 4× | 41% |
| same test scene, MSAA off | 19% |

MSAA 4× at this resolution costs roughly 20 percentage points on its own.

## Licence

Written by the repository owner for an earlier prototype and included here under the repository's licence
(GPL 2).
