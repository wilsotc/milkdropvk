# MilkDropVK: initial custom-shape support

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

## Not supported in this patch

- `textured` / `tex_zoom` / `tex_ang` feedback-textured shapes.
- Additive blend mode, thick outlines, and more than one shape instance per
  slot (`num_inst` / `instance`). The shader currently does source-alpha
  triangle blending only. The loader warns for these static options.
- Exact MilkDrop rasterization, color wrapping, and legacy aspect
  adjustment. Radii here are scaled using the framebuffer's height/width.
- Correct interleaving of shapes and built-in wave draw order: the existing
  Vulkan pipeline draws both standard waves and custom shapes in dedicated
  passes, with shapes after the built-in wave.

**Passing CPU fixtures do not imply the Vulkan output has been verified.**
The current 69-fixture harness still marks every GPU case `NOT_VERIFIED`.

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
