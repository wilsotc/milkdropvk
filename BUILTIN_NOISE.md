# Geiss-compatible native noise textures

References: [Geiss preset authoring guide, section 3f](https://www.geisswerks.com/milkdrop/milkdrop_preset_authoring.html),
[MilkDrop-derived source, generated textures and cubic interpolation](https://github.com/WACUP/vis_milk2/blob/master/vis_milk2/plugin.cpp).
The guide describes conceptual noise periods; actual storage and lattice spacing
follow the source's texture creation calls:

| Name | Actual image | Random lattice | Spacing |
|---|---|---|---|
| noise_lq | 256 x 256 | 256 x 256 | 1 |
| noise_lq_lite | 32 x 32 | 32 x 32 | 1 |
| noise_mq | 256 x 256 | 64 x 64 | 4 |
| noise_hq | 256 x 256 | 32 x 32 | 8 |
| noisevol_lq | 32 x 32 x 32 | 32 x 32 x 32 | 1 |
| noisevol_hq | 32 x 32 x 32 | 8 x 8 x 8 | 4 |

Generate stable independent RGBA8 control points, then perform periodic cubic
interpolation along each dimension, quantizing to bytes after each axis.
The CPU data is generated once on first use and reused across preset loads.
The random seed and distribution are deterministic port choices, not an
exact reproduction of the original startup RNG. 2D images carry box-filtered
mip chains; 3D images have one mip. Vulkan samples the images directly, with
point/linear filters and wrap/clamp addressing for all six names. `texsize`
reports physical image width/height and reciprocal values. Volume depth is
not packed into that uniform, consistent with its four-component contract.

The existing stage-local upload path is used for both built-in and disk images.
Eight disk samplers and twelve total (counting noise aliases) per stage are
allowed; unused declarations are removed. The four main/blur descriptors plus
twelve image slots stay within Vulkan's guaranteed 16 fragment samplers.
GPU images currently upload at preset change and are not shared among aliases;
the generated CPU bytes are cached. No changes to SDR/HDR presentation or the
RGBA8 recursive canvas. Missing or failed uploads still cause stage-local
fallback with diagnostic logging. No external assets required for built-in noise.

## Validation

Run CTest as usual. `pixel_shader_noise_math` checks dimensions, cubic seams,
mip generation, stable data, stage and sampler types. `pixel_shader_translation`
loads the numerical fixture and compiles GLSL with glslc if configured.

```sh
env -u MILKDROPVK_HDR ./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_native_noise_checks.milk --fps 120
```

Expected green: all six sizes, deterministic byte values, wrap/clamp, bilinear
and trilinear checks succeed. Red indicates a mismatch. Logs should list nine
built-in texture requests followed by programmable composite active.
The original fixture pairs (`comp_noise_*`, `comp_noisevol_*`) and
`comp_rotation_noise.milk` remain available for subjective evaluation.
