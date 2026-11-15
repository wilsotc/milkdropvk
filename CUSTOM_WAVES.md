# Custom Waves — initial functional stage

This stage adds four independent `wavecode_0`–`wavecode_3` slots, and the
`wave_N_init*`, `wave_N_per_frame*`, and `wave_N_per_point*` EEL sections.
Each slot has its own pool for private `t` variables and general user variables.
The main per-frame `q1`–`q32` values flow into each custom wave; modifications
inside a wave do not leak into the main script or neighbouring waves. Within
a wave, per-point variables persist between successive samples.

Supported static/per-frame settings: `enabled`, `samples` (0–512), `bSpectrum`,
`bUseDots`, `bAdditive`, `sep`, `scaling`, `smoothing`, base RGBA. Per-point
`sample`, `value1`, `value2` (audio inputs) and editable `x`, `y`, `r`, `g`, `b`, `a`
are exposed; both PCM and spectrum are interpolated from the SoundInfo buffers.

Output uses four independent draw ranges in the existing Vulkan line/point,
alpha/additive pipelines, alongside the built-in wave. The increased buffer
capacity accommodates all 4×512-point wave slots.

Classic `bDrawThick` for custom waves and `bWaveThick` for built-in waves are
rendered by four screen-pixel offset draws, a portable replacement for Vulkan
wideLines. The vertex shader now emits 1px points before thick passes, making
thick dots approximately 2×2px. Point-list fixtures with only 16 samples
are intentionally sparse; `wave_dots_dense.milk` tests 128 points.

Per-point RGBA channels now follow classic 8-bit wrapping (`int(v*255) & 255`)
instead of clamping. The conversion runs before line midpoint interpolation;
a value such as red=1.2 wraps to byte 50 rather than saturating to red=255.
Negative alpha is also converted through the same byte path. The helper
handles very large and nonfinite outputs without undefined integer casts.

Known gaps: Audio amplitude normalization and smoothing are approximations
because MilkDropVK stores normalized PCM rather than DirectX's raw sample units.
The custom-wave feature tests validate semantics independently of pixel-perfect
reference frames. Full Vulkan functionality must be checked on your workstation.
