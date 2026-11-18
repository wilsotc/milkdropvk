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

## Layer order

MilkDrop 2's `RenderFrame` (`milkdropfs.cpp`, Nullsoft/Geiss source, see
https://github.com/WACUP/vis_milk2/blob/master/vis_milk2/milkdropfs.cpp)
draws motion vectors into the old feedback texture before warp, then draws
custom shapes, custom waves, the native wave and classic sprites/borders into
the new feedback texture. MilkDropVK now follows this order for its existing
layers. Center darkening is drawn after the native waveform and before borders.
Exact motion-vector geometry remains separate compatibility work; blur scheduling is unchanged.

A compatible LOAD render pass preserves old feedback while drawing untextured
motion vectors. It binds the opposite feedback image so the active attachment
cannot alias the shape fragment shader's sampler. Full-image dependencies
order color writes and arbitrary-coordinate graphics/compute reads across passes
and frames. The prepass is skipped on the first frame after feedback allocation,
matching the reference's clear of old feedback. The normal clear pass then warps
old into new. Shape draws are kept in distinct buffer ranges and never batch
across layer boundaries. Native wave topology/blending is rebound after the
custom-wave loop. Borders still draw last, before presentation.

Capture three deterministic SDR frames using the existing presentation probe:

```bash
for fixture in layer_order motion_before_warp_zero motion_before_warp_hold; do
    env -u MILKDROPVK_HDR MILKDROPVK_PRESENT_CAPTURE=1 \
        MILKDROPVK_PRESENT_CAPTURE_FRAME=8 \
        MILKDROPVK_PRESENT_CAPTURE_PATH="$PWD/reports/fidelity/$fixture.ppm" \
        ./build/milkdropvk --preset "tests/fixtures/milkdrop/augmentations/$fixture.milk" \
        --fps 60 --audit-frames 8
done
python3 scripts/check_augmentation_order.py reports/fidelity/{layer_order,motion_before_warp_zero,motion_before_warp_hold}.ppm
```

The overlapping-color fixture must show a red canvas, green horizontal custom
wave, blue nearly vertical native waveform above the green at its intersection,
and yellow outer border above all three. The decay-zero fixture must stay black;
its nonzero-decay counterpart must show green vectors. These are tolerant
functional checks, not comparisons against another renderer's exact pixels.

## Center darkening

`bDarkenCenter` sets the default value of writable per-frame `darken_center`.
A nonzero value enables a diamond of four black alpha-blended triangles in the
new feedback image, after the native waveform and before the borders. The
reference DrawSprites uses a vertical clip-space half-size of 0.05, horizontal
half-size scaled by aspectY, and center opacity 23/255 (packed 3/32 alpha).
The outer vertices are transparent. This is independent of `bDarken`, which is
a presentation-only nonlinear filter. Authored composite shaders also observe
the dimmed main texture. Turning the effect off does not erase its prior feedback.

```bash
mkdir -p reports/fidelity
for fixture in center_darken_off center_darken_on center_darken_authored center_darken_persist; do
    env -u MILKDROPVK_HDR MILKDROPVK_PRESENT_CAPTURE=1 \
        MILKDROPVK_PRESENT_CAPTURE_FRAME=8 \
        MILKDROPVK_PRESENT_CAPTURE_PATH="$PWD/reports/fidelity/$fixture.ppm" \
        ./build/milkdropvk --preset "tests/fixtures/milkdrop/augmentations/$fixture.milk" \
        --fps 60 --audit-frames 8
done
python3 scripts/check_center_darkening.py reports/fidelity/center_darken_{off,on,authored,persist}.ppm
```

The persistence fixture paints gray only during the first 0.05 seconds and
then turns off both the fill and center darkening. At frame eight the dimmed
center must still be visible in feedback. The other captures use a continuously
refreshed gray fill, isolating one application of the effect.
