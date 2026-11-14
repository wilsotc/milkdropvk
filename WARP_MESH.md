# Experimental CPU EEL / Vulkan per-pixel warp mesh

Use `./build/milkdropvk --preset presets/starter-mesh.milk --mesh 64x48`.
`--mesh COLSxROWS` configures grid **cells**; defaults 64x48, allowed
2..128 by 2..96. The grid shares 65x49 points at the default resolution;
triangles are uploaded each frame without an index buffer. This is a
correctness-first CPU reference implementation, not yet optimized.

`per_pixel_N` statements execute in numeric order at each mesh grid point,
after `per_frame_N`. Built-ins `x`, `y` in [0,1], `rad` measured from
(0.5,0.5), and `ang=atan2(y-0.5,x-0.5)` are supplied per point. Other
per-frame variables including `q1` and audio levels are inherited; changes
inside a pixel do not persist to subsequent pixels/frames.

The CPU evaluates each point's `zoom,rot,dx,dy,cx,cy,sx,sy,warp` and
subtracts the uniform mapping. The resulting UV displacement is interpolated
by the Vulkan vertex mesh, then added to the existing shader's uniform
feedback transform. Keyboard global warp controls remain functional.
When no `per_pixel_N` exists, the old fullscreen feedback pipeline is used.

This is **not** full NSEEL or MilkDrop shader compatibility. No per-vertex
custom waves/shapes, `warp_*/comp_*` HLSL, per-pixel functions outside the
supported expression subset, or the original grid/motion math. Coordinates
are normalized rather than exact MilkDrop aspect-corrected rad/ang semantics.
Some MilkDrop presets may look different or reject unsupported syntax.

For a quick check, run `ctest --test-dir build --output-on-failure`, then
press 1, 2, 3 to view geometry over the mesh-warped feedback. R reloads.
