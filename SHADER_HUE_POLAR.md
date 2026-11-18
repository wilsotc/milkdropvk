# Geiss shader hue and polar coordinates

References:
- https://www.geisswerks.com/milkdrop/milkdrop_preset_authoring.html (per-vertex shader inputs)
- https://github.com/WACUP/vis_milk2/blob/master/vis_milk2/milkdropfs.cpp (the released MilkDrop lineage, UvToMathSpace, ApplyShaderParams and ShowToUser_Shaders)

Shader `aspect.xy` now uses the original long-axis unity convention: `(1,h/w)` for landscape and `(w/h,1)` for portrait. `aspect.zw` is the reciprocal. Both programmable stages derive polar coordinates from unwarped screen UV, not the mutable warped lookup. `rad` is zero at center and one at corners. `ang` follows the released source's `atan2(y,x)` wrapped into [0,2*pi), with top-down UVs and a defined zero at the center. The guide's description of the wrap seam differs from the source; the implementation follows the source arithmetic.

The composite-only `hue_shader` is an animated spatial RGB field. Four corner colors are computed once per frame, using the reference frequency, base phase, corner spacing and peak normalization. The session-wide phase offsets are deterministic port-specific values; they do not restart on preset reload. Four padded vec4s are appended to the existing std140 buffer. The shader interpolates the corners bilinearly; the original generates the colors on a tessellated mesh, quantizes vertices to 8-bit, and interpolates triangles. The port evaluates polar coordinates per fragment as well, avoiding the old mesh seam artifacts. These differences are intentional approximations, not a claim of pixel-identical interpolation. Legacy fixed-function `fShader` and EEL per-vertex coordinates have not been changed in this patch. The programmable hue color is not automatically multiplied into the output: presets choose how to apply it.

The RGBA8 feedback canvas and HDR display path remain unchanged.

## Validation

Build and run CTest. The existing `shader_preset_inputs` and `pixel_shader_translation` tests cover the hue range, animation and deterministic replay, stage restrictions, helper access, polar source and fixture translation. The translator test compiles generated GLSL if glslc is configured.

```sh
env -u MILKDROPVK_HDR ./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_hue_polar_checks.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_hue_polar_visual.milk --fps 120
```

The first should be green throughout the window, including after resizing into portrait and square shapes. The second displays an animated pastel hue field in the upper half and red radius/green angle in the lower half. The numerical fixture tests composite inputs; warp source is also covered by the translator test, not by GPU readback here.
