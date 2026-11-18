# Geiss shader hue and polar coordinates

References:
- https://www.geisswerks.com/milkdrop/milkdrop_preset_authoring.html (per-vertex shader inputs)
- https://github.com/WACUP/vis_milk2/blob/master/vis_milk2/milkdropfs.cpp (the released MilkDrop lineage, UvToMathSpace, ApplyShaderParams and ShowToUser_Shaders)

Shader `aspect.xy` uses `(1,h/w)` for landscape and `(w/h,1)` for portrait. `aspect.zw` is the reciprocal. Both programmable stages derive polar coordinates from **unwarped** screen UV, but the actual original implementation uses different conventions:

- Warp: raw aspect-scaled radius, signed y-up angle (-pi..pi), using the warp mesh. The left midpoint seam gets opposite signed pi in upper/lower triangles. The center is zero. Even row counts align the mesh to the seam; odd row counts remain supported but do not exactly align it. The analytic fullscreen fallback retains these conventions without vertex interpolation.
- Composite: corner-normalized radius, top-down angle [0,2*pi], using a dedicated 32x24 vertex grid (30x22 nondegenerate cells). Cubic spacing concentrates vertices near the center. Duplicate axis vertices carry quadrant-specific angles, and quadrant-dependent triangle diagonals follow the reference. No D3D9 half-texel translation is added to the Vulkan output.

These distinctions follow the actual vertex initialization and draw code, not the guide's simplified ranges. The EEL/transform math is unchanged by this patch. See the reference `plugin.cpp` (grid allocation), `plugin.h` (FCGSX/Y), and `milkdropfs.cpp` (WarpedBlit_Shaders and UvToMathSpace).

The composite-only `hue_shader` remains an animated spatial RGB field with bilinear interpolation of four frame colors. The original quantizes the vertex colors and interpolates triangles; that is separate work. Session-wide phase offsets are deterministic port-specific values. The programmable hue color is not automatically multiplied into the output.

The RGBA8 feedback canvas and HDR display path remain unchanged.

## Validation

Build and run CTest. The existing `shader_preset_inputs` and `pixel_shader_translation` tests cover the hue range, animation and deterministic replay, stage restrictions, helper access, polar source and fixture translation. The translator test compiles generated GLSL if glslc is configured.

```sh
env -u MILKDROPVK_HDR ./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_hue_polar_checks.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_hue_polar_visual.milk --fps 120
```

The first should be green throughout the window, including after resizing into portrait and square shapes. The second displays an animated pastel hue field in the upper half and red radius/green angle in the lower half. The green fixture checks aspect, bounds and hue. The stage-specific numerical checker `scripts/check_vertex_polar.py` checks the new warp and composite fixtures, including points near both angle seams, against independent triangle interpolation. Capture `vertex_polar_warp_gpu.ppm` and `vertex_polar_warp_cpu.ppm` using `warp_vertex_polar.milk`, `--mesh 4x4`, frame 1 and deterministic replay; force the CPU mesh for the second capture. Capture `vertex_polar_comp.ppm` using `comp_vertex_polar.milk`, frame 1. Then run `python3 scripts/check_vertex_polar.py reports/fidelity`.
