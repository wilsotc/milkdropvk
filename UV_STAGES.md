# MilkDropVK: tracing source UV stages

This patch is based on the Git state *after* the optional magenta
`uv-range-debug` shader patch. It removes that temporary test and makes UV
inspection a **presentation-only mode** instead of contaminating ping-pong
feedback textures with diagnostic magenta/yellow.

## Controls

- `N`: cycle six modes:
  - 0: normal rendering (the default).
  - 1: base destination UVs (red=U, green=V).
  - 2: global source UVs from the effective GPU uniform transform.
  - 3: final source UVs (global + interpolated per-pixel mesh offset).
  - 4: mesh delta (neutral gray = zero, red/green change with signed X/Y offset).
  - 5: final out-of-range overlay (magenta only where final source UV is outside
    [0,1], yellow for NaN/Inf; otherwise the current feedback picture).
- `H`: print the original preset-mesh diagnostics AND new `[warp-uv]` statistics
  approximately every 120 frames. The latter applies current audio and keyboard
  controls, which the original preset-mesh statistics do not.
- `M`: toggle per-pixel mesh/global-only rendering.
- `B`: cycle border/clamp/repeat. It does **not** alter the raw UV diagnostic;
  this is deliberate because all three samplers can hide out-of-range UVs.
- `V`: optional destination grid overlay, also shown in diagnostic modes.
- `L`: existing per-pixel displacement limit.

## Pipeline

`shaders/warp_uv_common.glsl` contains the shared global GPU transform.
`feedback.frag` and `mesh_feedback.frag` sample it during the feedback pass.
`uv_stage.frag` and `mesh_uv_stage.frag` reproduce the same mapping while drawing
**directly to the swapchain**, after the audio waveform and feedback passes.

`src/renderer/warp_uv_math.h` mirrors the shader math for numerical tests and
coarse CPU statistics. Those statistics count **grid nodes**, not the entire
rasterized fragment coverage; interpolation and GPU floating-point precision
may still produce different pixel-level out-of-range areas.

The key comparison is `globalOutside` versus `finalOutside`:
- A large `globalOutside` already present with mesh off indicates that the
  global transform (zoom, rotation, stretch, translation, audio) is enough to
  push source UVs outside the texture.
- Additional `finalOutside` when mesh is on indicates per-pixel offsets matter.
- `reversed` and `degenerate` describe the FINAL source-UV mapping of grid
  triangles, not the undeformed rectangular destination grid.

Out-of-range samples and foldovers can be **intentional preset effects**.
This diagnostic is not an unconditional clamp. The default sampler behavior,
visual effects, PipeWire capture, and existing keyboard controls are preserved.

Known limitation: per-pixel offsets are computed from the original preset-only
frame transform, while Q/E and A/D are deliberately kept as global GPU offsets.
That is the present port's documented composition behavior, not a claim of
exact parity with MilkDrop3's full equation evaluation.

## Build

```sh
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
./build/milkdropvk --preset presets/starter-mesh.milk --mesh 64x48
```

Shader compilation uses `glslc` with a project shader include path. GLSL and
Vulkan runtime behavior must be verified on a machine with those development
packages and a working Vulkan driver.
