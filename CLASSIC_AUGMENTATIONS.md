# Classic borders and motion vectors (MilkDropVK)

This adds `ob_size`, `ob_r/g/b/a`, `ib_size`, `ib_r/g/b/a`,
`mv_x/y`, `mv_dx/dy`, `mv_l`, `mv_r/g/b/a`, and aliases
`nMotionVectorsX/Y` and legacy `bMotionVectorsOn`.

All fields can be assigned from `per_frame_N` EEL. Classic borders are
contiguous non-overlapping inner/outer rectangular rings. Their sizes are
normalized 0–0.5 (relative to screen axes). The inner ring starts at the
inner edge of the outer ring. Alpha is straight-alpha composited into the
recursive feedback render target, so these features persist and move as
later frames sample the feedback image. They do **not** run in the
presentation-only gamma/echo/color-filter pass.

Motion vectors use 1-pixel screen-space quads, one per grid point, and
show the inverse of the global feedback UV mapping (with preset zoom,
rotation, translation, scale, warp and analyzed bass/mids). Grid counts
are clamped to 64×48; fractions fade the last row/column. `mv_dx/y`
offset the placement grid, and `mv_l` controls trail length; zero length
is a tiny visible mark, not an invisible line. The Vulkan shape buffer
is enlarged so a full 64×48 grid cannot be truncated.

## Current scope limitation

The visualized trails use **global** warp parameters only. They do not yet
sample the additional `per_pixel_N` CPU/GPU warp mesh displacement or
interactive Q/E/A/D manual offsets. Accordingly, motion-vector orientation
may differ from the actual flow field for custom spatial warp presets;
this remains a follow-up issue. The present fixture suite validates
parameter semantics and generated CPU triangles, not Vulkan output.

## Regression and visual tests

`ctest --test-dir build --output-on-failure`

`python3 scripts/fixture_compatibility.py --probe build/fixture_probe`

For a visible static border compare:

`./build/milkdropvk --preset tests/fixtures/milkdrop/augmentations/outer_border_alpha_off.milk --fps 120`

`./build/milkdropvk --preset tests/fixtures/milkdrop/augmentations/outer_border_alpha_on.milk --fps 120`

For motion vectors:

`./build/milkdropvk --preset tests/fixtures/milkdrop/augmentations/motion_alpha_off.milk --fps 120`

`./build/milkdropvk --preset tests/fixtures/milkdrop/augmentations/motion_alpha_on.milk --fps 120`

Borders and vectors must appear as overlays on top of the waveform and
accumulate into recursive feedback. For motion-vector tests use a static
image and consistent audio when possible; compare the same fixture at
similar frame times instead of pixel-for-pixel projectM matching.
