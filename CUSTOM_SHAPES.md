# MilkDropVK: custom-shape rendering and instancing

This patch implements a **subset** of `shapecode_0` through `shapecode_3`
using the existing feedback-pass triangle pipeline. All of these basic
polygons can be audio-reactive through custom `shape_N_per_frame` EEL.

## Supported now

- Four independent `shapecode_N_*` static slots.
- `enabled`, `sides` (3–100), `x`, `y`, `rad`, `ang`.
- Center and edge RGBA (`r/g/b/a`, `r2/g2/b2/a2`) with interpolated triangle
  color/alpha, plus a thin `border_r/g/b/a` outline.
- `shape_N_init1` / `shape_N_per_frame1` and underscore-number variants.
- Custom shape user-variable pools, local `t1`–`t8` and inherited `q1`–`q32`
  from the preset's per-frame stage. Preset `q` variables are not overwritten
  by code inside individual shapes.
- CPU geometry and `.milk` fixture tests. Malformed custom-shape EEL disables
  only the affected shape, with a warning, instead of aborting the preset.

## New in stage 2

- Textured polygon fills (`textured`, `tex_zoom`, `tex_ang`) with local UV fan
  mapping, sampling the previous feedback image with the repeat sampler.
- Per-triangle alpha and additive Vulkan blend pipelines. Mixed instances
  preserve authored submission order; outlines remain solid colored.
- `num_inst` (1–1024) runs custom shape per-frame code once per instance with
  `instance` provided as read-only EEL input. Built-in/q/t variables reset for
  each instance while shape-local user variables can persist between them.
- Host-visible triangle vertex buffers now grow per synchronized frame slot
  when a preset requires more than the 32768-vertex initial capacity.

## Thick outlines

- `shapecode_N_thickOutline` maps to the writable shape EEL `thick` variable.
- A thick border repeats the one-pixel outline at four canvas-pixel offsets,
  retaining the original color, alpha and blend mode. The fan is drawn only
  once and the outline remains untextured. Each instance resets `thick` to
  its base value before per-frame code.
- No Vulkan wide-line feature is required. The geometry budget accounts for
  up to 27 vertices per side; buffers grow only on demand.
- Compare `shape_border_on.milk` with `shape_thick_outline.milk`;
  `shape_thick_dynamic.milk` switches from thin to thick after one second.
  CPU tests cover pixel offsets at multiple aspect ratios, opacity and
  per-instance control. Exact D3D9 line coverage is not claimed.

## Still incomplete

- Exact MilkDrop D3D9 subpixel rasterization.
- Shader-level visual output remains unverified until tested on the actual GPU.
- Exact MilkDrop rasterization, color wrapping, and legacy aspect
  adjustment. Radii here are scaled using the framebuffer's height/width.
- Correct interleaving of shapes and built-in wave draw order: the existing
  Vulkan pipeline draws both standard waves and custom shapes in dedicated
  passes, with shapes after the built-in wave.

**Passing CPU fixtures do not imply the Vulkan output has been verified.**
The current 75-fixture harness still marks every GPU case `NOT_VERIFIED`.

## Try it

```sh
./build/milkdropvk \
  --preset tests/fixtures/milkdrop/custom_shapes/shape_enabled.milk --fps 120
./build/milkdropvk \
  --preset tests/fixtures/milkdrop/custom_shapes/shape_border_on.milk --fps 120
./build/milkdropvk \
  --preset tests/fixtures/milkdrop/custom_shapes/shape_dynamic.milk --fps 120
```

The first example should show a stationary red-to-green pentagon on black.
The second adds a blue outline. The dynamic fixture shifts its center in
response to `time` through the main preset `q1` variable.

## New visual fixture pairs

```sh
./build/milkdropvk --preset tests/fixtures/milkdrop/custom_shapes/shape_texture_on.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/custom_shapes/shape_additive_on.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/custom_shapes/shape_instances_four.milk --fps 120
```

Each fixture isolates a particular static feature. Compare with its `_off` or
`_one` counterpart with the same audio to validate the feature, not exact frames.
