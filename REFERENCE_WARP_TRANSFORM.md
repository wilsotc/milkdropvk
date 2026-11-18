# Reference warp transformation

The preset-active warp mapping now uses the transform order and animated
coefficients from the MilkDrop 2.25c reference (`milkdropfs.cpp`, WarpedBlit
vertex calculation), and its aspect-corrected math-space convention.
Reference: https://github.com/projectM-visualizer/milkdrop2/blob/f05b0d811a87a17c4624170c26c93bac39b05bde/src/vis_milk2/milkdropfs.cpp#L1767-L1905

- `fZoomExponent` maps to the writable EEL variable `zoomexp`.
- `fWarpScale` and `fWarpAnimSpeed` are static controls; neither aliases a
  user-written variable. All three reset on preset reload.
- Zoom is screen-centered, then stretch and rotation use the authored center.
  Four animated displacement terms precede rotation. Translation subtracts
  dx/dy from source coordinates. The inverse aspect transform comes last.
- Per-pixel EEL x/y are aspect-adjusted; rad is normalized at the corners;
  ang is wrapped to [0,2pi). The demo path retains its old audio-driven motion;
  loaded presets no longer receive implicit bass/mid transform offsets.
- CPU mesh and motion-vector sampling use the same numeric helper. Generated
  GPU mesh and authored/fullscreen/classic warp use the common GLSL helper.

This is a bounded implementation, not complete D3D9 raster equivalence. The
existing positive-zoom and transform safety bounds remain, with effective zoom
bounded to [0.0001,10000], zoomexp to [0.01,100], and signed warp to [-10,10].
The mesh now evaluates global and local UV at vertices and interpolates both across
the same triangles. Global-only presets use a procedural GPU grid with no EEL
inputs, with a zero-offset CPU mesh fallback. M disables local EEL, not the grid.
Wide rotation ranges and exact D3D9 texel alignment remain separate work.
Programmable shader rad/ang interpolation is described in SHADER_HUE_POLAR.md.

For coarse-grid validation, capture the same two fixtures with `--mesh 4x3`,
with and without `MILKDROPVK_FORCE_CPU_MESH=1`. Name the captures
`warp_grid_{global_gpu,global_cpu,local_gpu,local_cpu}_{1,61}.ppm` and run
`python3 scripts/check_warp_grid.py reports/fidelity`. The checker uses
triangle barycentric interpolation of unclamped vertex UVs, and rejects the
previous analytic per-fragment mapping.

## GPU validation

The two `reference_warp_{global,local}.milk` fixtures encode source UV in red
and green (blue=0). Capture frames 1 and 61 at 60 FPS using deterministic
capture and `--audit-frames`. Run local once normally and once with
`MILKDROPVK_FORCE_CPU_MESH=1`. Name captures `warp_reference_{global,gpu,cpu}_{1,61}.ppm`
and run `python3 scripts/check_reference_warp.py reports/fidelity`.
The checker allows up to 3 channel codes and mean error 1 for its 81 probes.
The motion-vector fixture now negates authored dx to preserve the intended
outward geometry with the corrected source-direction convention; its existing
capture checks remain unchanged.
