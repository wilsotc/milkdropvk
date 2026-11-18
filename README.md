# MilkDropVK starter skeleton

MilkDropVK targets Ryan Geiss's original **MilkDrop 2.25c** (2013) preset language and rendering behavior on Linux/Vulkan. It deliberately does not target MilkDrop 3 or later forks. See [GEISS_225C_PROFILE.md](GEISS_225C_PROFILE.md) for the enforced boundaries and important remaining fidelity gaps.

## Requirements

- CMake 3.24+
- A C++20 compiler
- SDL2 development package
- Vulkan loader + headers
- A Vulkan-capable driver

On Debian/Ubuntu-like systems:

```bash
sudo apt install build-essential cmake libsdl2-dev libvulkan-dev pkg-config
```

On Fedora:

```bash
sudo dnf install gcc-c++ cmake SDL2-devel vulkan-loader-devel vulkan-headers pkgconf-pkg-config
```

## Build

```bash
cmake -S . -B build
cmake --build build -j
./build/milkdropvk
```

## Notes

- This starter intentionally favors a clean compile over feature completeness.
- The Vulkan renderer currently creates an instance/device/surface/swapchain, but does not yet record draw commands.
- The runtime, preset system, audio path, and legacy adapters are stubbed so you can incrementally port behavior.

## Framebuffer feedback milestone

See [FEEDBACK.md](FEEDBACK.md) for the two-image Vulkan feedback pipeline,
shader controls, synchronization design, and smoke-test checklist.

## Frame-rate cap

The application defaults to 60 FPS. Use `--fps` to override that cap:

```bash
./build/milkdropvk --preset presets/starter-mesh.milk --mesh 64x48 --fps 120
./build/milkdropvk --fps 0  # uncapped benchmark
```

Accepted values are 0 through 360; `--fps=N` is also accepted. Invalid or
missing values cause a command-line error before SDL/Vulkan initialization.
`MILKDROPVK_MAX_FPS` remains supported when `--fps` is omitted; the command-line
value always takes precedence. Display/Vulkan presentation may still constrain
actual frame throughput.


Programmable MilkDrop 2 shader_body subset: see [PROGRAMMABLE_SHADERS.md](PROGRAMMABLE_SHADERS.md).

### GPU blur verification (Stage 10)

An opt-in, fence-synchronized Vulkan readback captures one packed blur level as
PPM for paired `.milk` comparisons. See `PROGRAMMABLE_SHADERS.md` and
`scripts/blur_gpu_compare.py`; set `MILKDROPVK_BLUR_CAPTURE=comp:2`. Disabled
by default and independent of window screenshots or reference renderers.

### Reproducible GPU blur probes

Use `MILKDROPVK_DIAGNOSTIC_REPLAY=1` together with the Stage 10
`MILKDROPVK_BLUR_CAPTURE` options to supply a fixed-step frame clock and
zero audio. Repeat the **same** preset before comparing two presets. See
`PROGRAMMABLE_SHADERS.md` for commands and the distinction between raw packed
RGB bytes and decoded blur brightness.

### Spatial GPU blur comparison (Stage 12)

With deterministic Stage 11 Blur 2 captures for the same-range
`comp_blur_edge_propagation_reference/modified` pair, run:

```sh
python3 scripts/blur_gpu_compare.py \
    reports/fidelity/edge-reference.ppm \
    reports/fidelity/edge-modified.ppm \
    --decoded-reference-range 0.2,0.85 \
    --decoded-candidate-range 0.2,0.85 \
    --spatial-report --expect-darkening
```

This reports changed-image bounds and 3x3 change counts, and checks that
at least one pixel darkens without significant brightening elsewhere. It
requires equal effective packed ranges. See `PROGRAMMABLE_SHADERS.md` for
ROI selection and the distinction from reference-renderer fidelity.

### Binomial GPU blur kernel (Stage 13)

The GPU blur compute shader now uses nine bilinear samples to implement a
separable five-tap binomial low-pass approximation, with a matching CPU
reference and `pixel_shader_blur_filter` CTest. Stage 12 deterministic PPM
captures are useful as pre-change controls. See `PROGRAMMABLE_SHADERS.md` for
the repeatability, same-range edge-darkening and pre/post filter comparisons.

**Stage 14 programmable shader q registers:** `q1`–`q32` are available as
invocation-local copies of preset EEL scalars in both warp and composite shaders.
See [PROGRAMMABLE_SHADERS.md](PROGRAMMABLE_SHADERS.md) for isolation fixtures
and GPU capture verification; no general HLSL support is implied.


**Stage 15 programmable shader lvalues:** shader bodies may modify the
local `uv` coordinate and output/local vector components (`ret.r`, `ret.rgb`,
`uv.x`, `color.rg`). Destination swizzles are validated for width and
uniqueness; `uv_orig` remains protected and q-register writes affect only
the current invocation. See [PROGRAMMABLE_SHADERS.md](PROGRAMMABLE_SHADERS.md) for fixtures
and deterministic GPU readback comparison.

### Stage 16: channel-specific shader verification

The paired warp fixtures `warp_component_red_{low,high}.milk` and
`warp_component_rgb_{low,high}.milk` exercise `ret.r` and `ret.rgb` output
assignments through recursive feedback. With Stage 11 deterministic replay
and Stage 10 Blur 2 capture, `scripts/blur_gpu_compare.py` now supports
`--channel-report`, `--expect-only-channels r`, and
`--expect-channels-changed rgb`. See `PROGRAMMABLE_SHADERS.md` for the
interpretation and equal-range requirement. Normal Vulkan rendering is unchanged.

### GPU composite presentation capture (Stage 17)

Use `MILKDROPVK_DIAGNOSTIC_REPLAY=1 MILKDROPVK_PRESENT_CAPTURE=1` to save
one final swapchain image to `reports/fidelity/present.ppm` (default frame 60).
`MILKDROPVK_PRESENT_CAPTURE_FRAME` and `MILKDROPVK_PRESENT_CAPTURE_PATH`
select the submitted frame and file. The opt-in capture is separate from
`MILKDROPVK_BLUR_CAPTURE` and requires swapchain transfer-source support.

### Composite-stage q32 and UV GPU verification (Stage 18)

Four isolated `.milk` fixtures exercise live EEL `q32` and writable `uv.x`
inside the **final composite** shader, using the Stage 17 final presentation
capture. Stage 18 adds no renderer changes. See
[PROGRAMMABLE_SHADERS.md](PROGRAMMABLE_SHADERS.md) for repeatability,
red-channel isolation, and composite-UV difference test commands.

Stage 19 adds a deterministic per-frame q32 composite fixture and a C++ temporal-register test; see [PROGRAMMABLE_SHADERS.md](PROGRAMMABLE_SHADERS.md#stage-19--deterministic-temporal-q32-composite-verification).

Stage 20 adds an adjacent-frame temporal EEL q32 fixture and C++ clock/register test; see [PROGRAMMABLE_SHADERS.md](PROGRAMMABLE_SHADERS.md#stage-20--adjacent-frame-temporal-q32-transition).

- Stage 21: numbered MilkDrop shader-body lines may split a single assignment
  across multiple lines; the bounded translator handles the full RHS and tests
  a real-preset-style multiline `lerp` composite. Matrix-heavy warp remains
  unsupported, and a successful translation is not proof of full preset fidelity.

### Custom-wave EEL persistence (Stage 22)

Custom-wave `per_point` EEL state now persists across frames within each wave
slot. This is required by stateful original presets such as ORB - Fireworks
Sparkle, which increment `state`/`yval`/`burst` until a launch becomes a burst.
Per-vertex output fields are regenerated independently, and state is cleared
when a new preset loads. Original shader warp compatibility is a separate gap.

### Real-preset EEL integer modulo

The EEL `%` and `%=` operators convert their operands to 32-bit integers
before taking the remainder, unlike the explicitly floating-point `fmod()`
function. This matters for presets that use `time%2` to alternate one-second
audio averaging buffers: a fractional remainder prevents the corresponding
`equal(...,0)`/`equal(...,1)` tests from accumulating samples and can suppress
custom-wave launch triggers. The GPU-generated EEL per-pixel path now uses a
matching `mdIntMod()` helper, while `fmod()` keeps its float semantics. A CPU
regression models the trigger in `ORB - Fireworks Sparkle.milk`.

### Geiss MilkDrop 2.25c compatibility policy

Newer preset-language extensions are rejected explicitly rather than silently
ignored: `.milk2`, `.shape`, `.wave`, custom wave/shape slots beyond 0..3,
built-in waveform modes outside 0..7, static shapes above 100 sides, and
later shader inputs such as `q33`–`q64`, `get_fft`, or mouse coordinates.
Original MilkDrop 2 shaders, blur textures, and normal custom waves/shapes
remain in scope. Vulkan and audio backend modernizations are retained.

The rule is about *what a preset can express*, not when or by whom a preset
was authored. Being accepted is **not** proof that every original effect is
implemented correctly: the project still has bounded HLSL and EEL support.
See [GEISS_225C_PROFILE.md](GEISS_225C_PROFILE.md) and run
`ctest --test-dir build --output-on-failure` for policy regressions.

### Optional HDR display (original `.milk` semantics preserved)

Set `MILKDROPVK_HDR=1` to request scRGB FP16 or HDR10/PQ presentation when
supported by the Vulkan surface and HDR-enabled compositor. Adjust
`MILKDROPVK_HDR_PAPER_WHITE_NITS=200` (80..400). The recursive Geiss 2.25c
RGBA8 feedback remains unchanged; HDR only extends final composite highlights.
The default remains SDR. See [HDR_PRESENTATION.md](HDR_PRESENTATION.md).
