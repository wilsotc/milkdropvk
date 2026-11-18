# Programmable MilkDrop 2 shaders — Stage 1

This stage implements a **bounded HLSL `shader_body` subset**, not arbitrary
Direct3D/HLSL bytecode or complete MilkDrop 2 shader compatibility.

## Supported `.milk` fields

`warp_1`, `warp_2`, ... and `comp_1`, `comp_2`, ... are assembled in numeric
order into a single `shader_body { ... }`. The INI backtick that precedes each
shader line is removed. These fields no longer count as silently ignored
static settings. Unknown HLSL produces an explicit per-stage warning and the
existing fixed-function pipeline is retained for that stage.

The supported subset includes:

- Local `float`/`float2`/`float3`/`float4` (and `half` aliases) declarations.
- Statements assigning to `ret`, `uv`, or declared locals (`=`, `+=`, `-=`, `*=`, `/=`).
  Stage 15 additionally supports distinct, type-checked writable component masks
  such as `ret.r`, `ret.rgb`, `uv.x`, or `color.rg`.
- Float/vector arithmetic, swizzles, and common basic math functions;
  `lerp` → scalar/vector overloads of GLSL `mix`, `frac` → `fract`, `saturate` → clamp.
- `tex2D(sampler_main, uv)`, `tex2D(sampler_fw_main, uv)` (bilinear repeat),
  `tex2D(sampler_fc_main, uv)` (bilinear clamp),
  `tex2D(sampler_pw_main, uv)` (nearest repeat), and
  `tex2D(sampler_pc_main, uv)` (nearest clamp), including swizzles.
  Point sampling uses `texelFetch` on the existing image binding; wrap and
  clamp match the documented normalized-UV edge behavior.
- Built-in `texsize` as `float4(width,height,1/width,1/height)` for the main
  feedback texture, evaluated on each fragment (and after resize).
- `uv`, `uv_orig`, `rad`, `ang`, `time`, `pi`. In the warp stage, `uv` is
  computed with the existing global warp and optional per-pixel EEL mesh;
  in composite, `uv` refers to the undistorted presentation coordinates.
- Static source compilation via `glslc` on preset change (not per frame).
  A failed GLSL compilation or Vulkan pipeline creation falls back to the
  classic stage without dropping the preset or its other shader.

Each generated fragment uses the existing descriptor layout. The warp fragment
runs **before** waves/shapes/borders and writes into recursive feedback; it
must implement its own decay (the `fDecay` property is not applied implicitly).
The composite fragment samples the **completed current feedback** and writes
only to the swapchain, not the next feedback frame. When a custom composite
shader is active, it replaces the classic fixed-function presentation pass.
The interactive UV diagnostic override still takes precedence over composite.

## Explicit limitations

- **Not** a general HLSL parser: bounded helper functions and preprocessing
  are described in [SHADER_LANGUAGE.md](SHADER_LANGUAGE.md). Loops, general
  matrix expressions, arrays, and arbitrary resource bindings remain unsupported.
  Named disk samplers are now available
  (see [EXTERNAL_TEXTURES.md](EXTERNAL_TEXTURES.md)). Subsequent stages
  added braced branching, blur/noise textures and bounded matrix support. Rejected code is reported, not guessed or partially executed.
- `sampler_main` remains bilinear repeat regardless of `bTexWrap`, consistent
  with MilkDrop 2's shader default. `sampler_fc_main` clamps to half-texel
  centers. Point samplers address the texture using integral texel indices.
- Built-in `rad` and `ang` currently use simple normalized UV geometry;
  exact MilkDrop aspect-correct coordinate semantics remain a gap. Q registers,
  random inputs, texture sizes, beat inputs and documented rotation inputs
  have been implemented in subsequent stages.
- The shader translator output and CPU parser are testable without Vulkan.
  Actual `glslc` and Vulkan pipeline/device behavior must be tested on the
  developer's Manjaro workstation. Existing 107 rendering fixture statuses
  remain `NOT_VERIFIED` until separate GPU tests run.
- The current PNG-feedback format is 8-bit UNORM; this is not high-dynamic-range
  feedback and will saturate output values outside [0,1].

## Isolated functional fixtures

```sh
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/warp_short_trails.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/warp_long_trails.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_unmodified.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_green.milk --fps 120
```

The first pair varies only a shader-defined warp decay factor: older shape
trails should persist longer in `warp_long_trails`. The second pair varies
only the composite color multiplier: its green tint must affect display but
**not** the recursive feedback. The fixture objects are intentionally static;
compare relative effects at similar elapsed times, not pixel-exact frames.

`comp_unsupported.milk` verifies that an unknown noise sampler triggers a
warning and classic composite fallback. `warp_and_comp.milk` exercises both
stages simultaneously. The `pixel_shader_translation` C++ test asserts
source-generation invariants and that unsupported syntax is rejected.

## Main sampler Stage 2 verification

The four `comp_zoom_{linear,point}_{wrap,clamp}.milk` fixtures differ only
by the main texture sampler. With the 3.33x magnification, the point cases
should have jagged hard-edged texel transitions while linear cases interpolate
neighboring texels. The filter pair fixtures are CPU-checked.  The independent
`pixel_shader_sampler_math` CTest checks negative UV, `u=1`, dimensions,
and clamped edges; the pixel shader translator test compiles the generated
shaders with `glslc` when present. None of these CPU tests establishes GPU
framebuffer semantics; GPU verification is separate.

The `comp_edge_point_wrap.milk` vs `comp_edge_point_clamp.milk` pair
forces sample coordinates past the texture's right edge (u up to 1.55).
The wrap version should show a *repeated copy* of the feedback polygon
near the right edge; the clamp version should stay dark there when the
feedback edge is black. This pair holds everything but the sampler name
constant, so it tests addressing independently of filtering.

## Stage 3 — bounded conditional expressions and live inputs

`if (scalar_boolean) { ... } else { ... }` supports blocks up to four
levels deep. Scalar comparisons, logical operators, bool locals, and `?:`
ternary expressions are supported. Later updates add user-defined helpers,
preprocessing, single-statement branches, and bounded `for`/`while` loops
with scalar integer counters and `break`/`continue` (see [SHADER_LOOPS.md](SHADER_LOOPS.md)).
Switch, arrays and arbitrary global declarations remain unsupported. Generated
GLSL uses compiler validation; parser support does not imply universal HLSL
syntax compatibility.

Additional uniforms: `fps`, `frame`, `pixelsx`, `pixelsy`, `aspect.xyzw`, and
`bass`, `mid`, `treb`, `vol` with their attenuated `_att` counterparts. The
beat values come from the same analyzed relative levels used by per-frame
preset EEL; the old debug spectrum remains unaffected. Frame index and FPS
use the renderer's `FrameInfo`. `aspect` uses the display dimensions with
unit maximum axis and inverse components `.zw`.

The `comp_branch_off/on` and `comp_ternary_off/on` fixtures isolate the
branch and ternary effects; `comp_audio_runtime` tests variable acceptance,
`comp_for_loop` checks integer for-loop acceptance, and
`comp_unsupported_do_while` checks stage-local fallback. Live screenshot
appearance is not an automated GPU correctness claim.

## Stage 4 — built-in 2D procedural noise samplers

Stage 4 accepts `tex2D(sampler_noise_lq, uv)`,
`sampler_noise_lq_lite`, `sampler_noise_mq` and `sampler_noise_hq`
inside either shader stage. Their declared dimensions are 256², 32²,
64² and 32² respectively, following the original preset-authoring guide.
It also accepts the corresponding `texsize_noise_*` float4 values and
`rand_frame.xyzw`. Optional `sampler sampler_noise_lq;` and
`float4 texsize_noise_lq;` declarations before `shader_body` are allowed.

**This is a procedural 2D noise texture surrogate, not a byte-identical
port of MilkDrop's internally generated noise texture resources.** Noise
values are computed from wrapped integer texel coordinates using a fixed
32-bit hash, and samples are bilinearly interpolated using a half-texel
center convention. Each texture's contents stay stable between frames;
`rand_frame` provides per-frame random UV offsets, not random regeneration
of texel contents. This requires no additional image descriptors or
staging buffers, but is more expensive than sampling a GPU-resident image
and does not duplicate original noise filtering/distribution precisely.

The `pixel_shader_noise_math` CPU test covers dimensions, wraparound,
hard-coded channel values, bilinear interpolation and parser rejection.
`pixel_shader_translation` additionally compiles generated GLSL with
`glslc` when present. Neither CPU test substitutes for GPU verification.
The fixture pairs isolate noise enablement, animated UV offset and noise
texture choice; none makes pixel-perfect comparisons to a reference
renderer because MilkDrop's built-in noise is randomly generated.

Visual checks:

```sh
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_noise_off.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_noise_on.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_noise_static.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_noise_animated.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/warp_noise.milk --fps 120
```

The volume samplers (`sampler_noisevol_*` and `tex3D`), blur samplers and
`GetBlur1/2/3`, external image samplers, and other arbitrary HLSL are **not
implemented** in Stage 4. They continue to trigger independent stage-local
classic fallback. The existing `comp_unsupported.milk` fixture now tests
an unsupported volume sampler instead of the newly supported 2D noise.

## Stage 5: `GetBlur1/2/3` (initial Vulkan multiscale blur)

- `GetBlur1(uv)`, `GetBlur2(uv)`, and `GetBlur3(uv)` return `float3` from three
  progressively downsampled feedback images (half-, quarter-, and eighth-size).
- The implementation performs linear-filtered `vkCmdBlitImage` downsampling in
  queue order, with explicit transfer/fragment barriers. Blur is rebuilt from
  **previous feedback before programmable warp** and from **completed current
  feedback after overlays, before programmable composite**. Blur images do not
  become the feedback history themselves.
- The blur images, views, and descriptors are allocated with the framebuffer;
  the image contents are generated only when an active programmable stage
  actually uses a GetBlur function. Descriptors use bindings 3, 4 and 5.
- Stage 5 uses a simple cascading 2x box-like linear-downsample approximation.
  Exact MilkDrop 2 multi-pass blur strength, `blur1_min/max`,
  `blur2_min/max`, `blur3_min/max`, `blur1_edge_darken`, packed/unpacked
  values, and arbitrary source texture samplers are not implemented. The stage
  is a functional stepping stone, not a claim of pixel-perfect reference blur.
- `GetBlur4` and other unknown calls are rejected with the usual stage-specific
  classic fallback. Unsupported HLSL is never silently executed.
- GPU synchronization and stage ordering are source-inspected and CPU-tested;
  the full Vulkan build and rendered output require a workstation check.


## Stage 6 — blur sample ranges and edge darkening (approximation)

This increment recognizes the `b1n/b1x`, `b2n/b2x`, `b3n/b3x`, and `b1ed`
`.milk` fields and exposes `blur1_min/max`, `blur2_min/max`,
`blur3_min/max` and `blur1_edge_darken` to both the EEL per-frame code and
programmable shader bodies. These parameters update GPU uniform values every
frame without regenerating SPIR-V. Ranges are bounded to [0,1]; reversed
ranges are sorted and narrower intervals are expanded to 0.1 safely.

**Important:** Unlike original MilkDrop, we do **not yet pack the blur images
into user-specified 8-bit color ranges or unpack them during GetBlur**. The
shader applies range clipping *after sampling* from existing uncompressed
UNORM blur images. The `blur1_edge_darken` effect is a simple 20%-edge vignette
applied by `GetBlur1`, not darkening baked into the blur pyramid: levels 2/3
will not inherit the vignette. These differences matter for presets that rely
on precision remapping, very narrow ranges, or edge feedback effects. Do not
mark those cases fully compatible based on this patch.

Test the sample-space controls with isolated fixtures:

```sh
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_blur_range_full.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_blur_range_clipped.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_blur_edge_none.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_blur_edge_high.milk --fps 120
```

Range-clipped should cap brightness; high edge-darkening should reduce light
near the viewport boundary. Paired fixtures change only one static parameter.
The EEL-driven fixture checks a varying `blur1_max` with synthetic frame time.

## Stage 7 — procedural 3D volume noise samplers

The built-in `sampler_noisevol_lq` (32×32×32) and `sampler_noisevol_hq`
(8×8×8) are accepted as `tex3D(sampler, float3(u,v,w))` sources in
**both** programmable warp and composite shader stages. An optional
`sampler sampler_noisevol_lq;` / `sampler sampler_noisevol_hq;` declaration
before `shader_body` is accepted. The shader translator rejects using a
volume sampler through `tex2D` or using `tex3D` with a main/2D sampler;
unsupported unknown volume names also fall back to the classic stage.

Each noise volume is computed procedurally from a distinct stable 32-bit
coordinate hash and trilinearly interpolated. Coordinates wrap independently
in X/Y/Z, with a half-texel center convention. The volume is **static**
across frames; animate the third coordinate with `time`, `rand_frame.z`, or
other supported shader inputs. Generated random texel values are *not* the
original MilkDrop texture contents. The procedural 3D samples require eight
hashed voxels per lookup and are more expensive than GPU-native 3D texture
fetches; measure 120-FPS behavior on the target GPU before adopting them as
an optimized implementation. The existing 2D-noise samplers and Vulkan blur
pyramid are unchanged. Arbitrary external texture files, other volume
samplers, and `texsize_noisevol_*` declarations remain unsupported.

The extended `pixel_shader_noise_math` test independently checks fixed
hash values, wrapped coordinates, voxel centers, trilinear midpoints, depth
variation, and sampler misuse. The `pixel_shader_translation` test compiles
both stage outputs with `glslc` on a workstation where it is installed.
The 9 new `.milk` fixtures include four setting-isolated pairs and one
invalid sampler, all marked `NOT_VERIFIED` for GPU output.

```sh
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_noisevol_off.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_noisevol_on.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_noisevol_static.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_noisevol_animated.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_noisevol_lq.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_noisevol_hq.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/warp_noisevol_on.milk --fps 120
```

Stage 6's blur-range packing and edge-treatment approximations remain
unchanged. They should be revisited separately rather than being treated
as fixed by adding volume noise.

## Stage 8 — blur dimensions and nested ranges

The Vulkan blur target dimensions now follow MilkDrop 2's approximate canvas
ratios: blur1 = 1/4 by 1/4, blur2 = 1/8 by 1/8 and blur3 = 1/16 by
1/16 (minimum 1 pixel per dimension, integer truncation). The GPU continues
to use linearly filtered image blits, so these are not the original separable
blur kernels or packed 8-bit blur textures.

The preset evaluator now sanitizes and nests the blur ranges at each frame:
blur2 lies inside blur1; blur3 lies inside blur2. Ranges narrower than 0.1
are widened safely when possible. This also applies to ranges changed by
per-frame EEL. The CPU blur math test includes an 8-bit encode/decode
reference and quantization error limits; **GPU blur images remain ordinary
UNORM colors, not range-encoded values**, and `GetBlurN` still clamps at
sample time. The edge-darkening surrogate is unchanged and does not feed
into the deeper blur levels. Real range encoding/unpacking and edge treatment
inside the blur generation passes remain separate milestones.

Check the new `comp_blur_nested_*` pairs with controlled synthetic feedback
or a repeatable visual input. CPU fixture expectations test the effective
nested settings, not pixels.

## Stage 9 — compute-encoded blur ranges and edge propagation

`GetBlur1/2/3` now read **normalized RGBA8 packed brightness values**,
which are decoded using the corresponding `b1n/b1x`, `b2n/b2x`, and
`b3n/b3x` ranges at sampling time. A dedicated `blur_pack.comp` pass
low-pass downsamples and range-encodes the feedback image at quarter,
one-eighth, and one-sixteenth of the canvas dimensions. Each deeper
level decodes the previous packed range before filtering and repacking
into its own nested range. `b1ed` edge attenuation is applied while
creating blur1, so levels 2 and 3 inherit that effect rather than
adding a separate sample-space vignette. The renderer allocates separate
blur pyramids for its two in-flight frame slots to avoid overwriting a
blur image that another command buffer is using.

All effects remain **functional approximations**: spatial filtering uses
four linearly filtered taps per output texel rather than original
MilkDrop 2's separable kernels, and `b1ed` uses a deterministic screen-edge
curve rather than the original treatment. The 8-bit encoding uses
round-to-nearest normalized UNORM. Normal/edge/nested ranges and
warp-versus-composite ordering are covered by deterministic CPU tests
and six paired `.milk` fixtures, but GPU output is **NOT_VERIFIED** until
workstation visual or capture checks are performed. Hardware without
RGBA8 storage-image support retains stage-local classic fallback.

Diagnostic fixtures:

```sh
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_blur_packed_range_reference.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_blur_packed_range_modified.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_blur_edge_propagation_reference.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_blur_edge_propagation_modified.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/warp_blur_edge_propagation_reference.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/warp_blur_edge_propagation_modified.milk --fps 120
```

## Stage 10 — GPU blur-image readback and differential checks

**No change to MilkDrop shader semantics in this stage.** It adds a bounded
opt-in diagnostic for the actual Vulkan RGBA8 blur image produced by Stage 9.
Previously all 162 CPU fixtures reported `NOT_VERIFIED` for GPU output. Shader
activation logs and C++ range-math assertions cannot prove that GPU writes
contain the intended pixels. The diagnostic captures a single source image
**after the compute pyramid**, via `vkCmdCopyImageToBuffer` and a host-coherent
staging buffer owned by the in-flight frame slot. It reads the buffer **only
once that slot's fence has completed**. Swapchain pixels, desktop compositing,
X11 screenshots, audio differences, and phase of another renderer do not enter
the captured data.

Select a stage and level with `MILKDROPVK_BLUR_CAPTURE=comp:2` (or `warp:1`,
`comp:3`, etc.). Optionally set `MILKDROPVK_BLUR_CAPTURE_FRAME=60` (a positive
**submitted frame index**, default 60), and
`MILKDROPVK_BLUR_CAPTURE_PATH=reports/fidelity/reference.ppm`. `P6` files are
RGB extracts of the **packed** blur image (the decoded image may differ). This
is not a screenshot of the application window. The probe is disabled entirely
when `MILKDROPVK_BLUR_CAPTURE` is unset.

For a paired range test, run both presets at the same resolution and selected
frame index (close the window only *after* you see `[blur-probe] captured`):

```bash
MILKDROPVK_BLUR_CAPTURE=comp:2 MILKDROPVK_BLUR_CAPTURE_FRAME=60 \
MILKDROPVK_BLUR_CAPTURE_PATH=reports/fidelity/range-ref.ppm \
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_blur_packed_range_reference.milk --fps 120

MILKDROPVK_BLUR_CAPTURE=comp:2 MILKDROPVK_BLUR_CAPTURE_FRAME=60 \
MILKDROPVK_BLUR_CAPTURE_PATH=reports/fidelity/range-mod.ppm \
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_blur_packed_range_modified.milk --fps 120

python3 scripts/blur_gpu_compare.py reports/fidelity/range-ref.ppm \
    reports/fidelity/range-mod.ppm --expect-difference
```

`blur_gpu_compare.py` checks matching dimensions, percentage of changed pixels,
mean RGB absolute difference in byte units, and maximum channel difference.
It rejects malformed/short PPM files and mismatched sizes. It deliberately
does **not** assert pixel-perfect agreement with MilkDrop/projectM or use
image MAE as a standalone compatibility score. Identical images are appropriate
for some unchanged-property fixtures; pass `--expect-identical` in those cases.

Important limitations: the rendered shape and audio/feedback state can evolve
with elapsed frames, so always capture at the same frame index, use fixtures
with controlled static geometry, and interpret small differences cautiously.
The readback does not itself verify correct shader decoding, GPU pipeline
barriers with a validation layer, or the original MilkDrop filter kernel.
Only one frame/level/stage is captured per process to bound overhead.

## Stage 11 — deterministic GPU-capture replay

Stage 10 correctly captured real Vulkan blur textures, but repeated captures of
`comp_blur_packed_range_reference.milk` at submitted frame 60 produced different
FNV checksums. The submitted frame number is **not** sufficient to stabilize
wall-clock shader inputs or the independently timed PipeWire audio stream.
Stage 11 adds an opt-in replay mode to make same-preset comparisons meaningful:

- Set `MILKDROPVK_DIAGNOSTIC_REPLAY=1`. The application skips PipeWire capture
  and passes zero-filled `SoundInfo` to the preset every frame.
- `FrameInfo` now uses `timeSeconds = frameIndex / fps`,
  `deltaSeconds = 1 / fps`, and `fps = fps` in that mode, regardless of actual
  rendering or window scheduling. Use the same `--fps` value in all paired runs;
  an uncapped render uses a 60 Hz virtual clock.
- Normal rendering is unchanged when the environment variable is unset. This
  mode is **not** an audio-reactivity test and does not reproduce random seeds
  from external renderers. It is designed to isolate the shader/preset variable.

Run the reference twice with separate output paths, then the modified preset:

```bash
cd ~/Downloads/milkdrop/milkdropvk-starter
for name in ref-a ref-b; do
  MILKDROPVK_DIAGNOSTIC_REPLAY=1 MILKDROPVK_BLUR_CAPTURE=comp:2 \
  MILKDROPVK_BLUR_CAPTURE_FRAME=60 \
  MILKDROPVK_BLUR_CAPTURE_PATH=reports/fidelity/$name.ppm \
  ./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_blur_packed_range_reference.milk --fps 120
done
python3 scripts/blur_gpu_compare.py reports/fidelity/ref-a.ppm reports/fidelity/ref-b.ppm --expect-identical
MILKDROPVK_DIAGNOSTIC_REPLAY=1 MILKDROPVK_BLUR_CAPTURE=comp:2 \
MILKDROPVK_BLUR_CAPTURE_FRAME=60 MILKDROPVK_BLUR_CAPTURE_PATH=reports/fidelity/mod.ppm \
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_blur_packed_range_modified.milk --fps 120
python3 scripts/blur_gpu_compare.py reports/fidelity/ref-a.ppm reports/fidelity/mod.ppm --expect-difference
```

**Readback values are packed, not linear color.** When blur ranges differ,
normalized RGBA8 byte values cannot be compared as direct color brightness.
For example, the reference fixture requests `b1=[0,0.9]`, `b2=[0.2,0.85]`;
the modified fixture requests `b1=[0,0.35]` and the nested level-2 range
becomes `[0,0.35]`. An increase in the mean encoded byte need **not** imply
a brighter decoded blur image. A byte-wise `--expect-difference` is only a
necessary functional check, not a validation of the decoding formula.

If same-preset replay still differs, keep both PPMs and investigate GPU state
or uninitialized image data rather than assuming the changed preset caused it.

The Stage 11 comparison script also accepts `--decoded-reference-range MIN,MAX`
and `--decoded-candidate-range MIN,MAX` to report **decoded** mean colors and
mean absolute differences alongside the original packed byte comparison. Use
the **effective nested range for the captured blur level**, not just the
raw `b2n/b2x` values when the parent range clips the child. For the paired
`comp_blur_packed_range` fixtures, the following values apply:

```bash
python3 scripts/blur_gpu_compare.py reports/fidelity/ref-a.ppm \
  reports/fidelity/mod.ppm --expect-difference \
  --decoded-reference-range 0.2,0.85 \
  --decoded-candidate-range 0,0.35
```

The decoded mean shows whether apparent brightness actually changed; the
raw packed byte mean may change in the opposite direction. Dynamic EEL blur
ranges require per-frame effective-range values; do not use these static
range arguments on dynamic range fixtures.

## Stage 12 — spatial and directional GPU blur checks

Stage 11 established identical repeated GPU captures for a fixed preset and
confirmed that changing `b1ed` from 0 to 0.95 changes 220 / 22,400 pixels
of a `comp:2` image. Because this pair uses the same effective Blur 2 range
`[0.2,0.85]`, packed-byte increases and decreases have the same direction
as decoded color changes.

Stage 12 extends the GPU blur capture comparator without changing rendering:

- `--spatial-report` reports the **inclusive changed-pixel bounding box**
  and changed-pixel counts in a **3 by 3 grid** (top-to-bottom rows). It says
  where output differs, not whether it visually matches original MilkDrop.
- `--expect-darkening` requires at least one significantly darker pixel in
  the selected ROI and no significantly brighter pixels anywhere. Both
  `--decoded-*` ranges must be supplied and **identical**. Do not enable
  this for effects expected to increase brightness or unequal ranges.
- `--region X0,Y0,X1,Y1` constrains the darker-pixel requirement to a
  normalized pixel-center ROI. The no-brightening assertion still covers
  the **whole** image. The default ROI is the entire image.
- `--direction-tolerance-8bit N` ignores channel changes of at most N
  packed levels when testing direction (default 1). All nonzero packed
  differences still count toward the bounding box and 3×3 distribution.

With Stage 11 deterministic captures of the existing pair:

```sh
python3 scripts/blur_gpu_compare.py \
  reports/fidelity/edge-reference.ppm \
  reports/fidelity/edge-modified.ppm \
  --decoded-reference-range 0.2,0.85 \
  --decoded-candidate-range 0.2,0.85 \
  --spatial-report --expect-darkening

# Optional follow-up after inspecting the 3x3 distribution:
python3 scripts/blur_gpu_compare.py \
  reports/fidelity/edge-reference.ppm \
  reports/fidelity/edge-modified.ppm \
  --decoded-reference-range 0.2,0.85 \
  --decoded-candidate-range 0.2,0.85 \
  --spatial-report --expect-darkening --region 0,0,0.333333,1
```

If the directional test fails, use the spatial report to determine whether
some pixels brightened before attributing it to the shader. This is a
semantic invariant for a controlled pair, **not** image MAE or a reference
renderer fidelity metric. No `.milk` semantics or blur kernels change, so
162 CPU fixtures remain the expected count; one new Python CTest is added.

## Stage 13 — binomial blur filtering (approximate kernel)

The Stage 9 GPU blur generator previously averaged four bilinear samples.
Stage 13 uses a separable five-tap binomial `[1,4,6,4,1]/16` low-pass filter
in each axis. Nine bilinear source lookups implement the 5×5 filter; the
source-texel offsets are `[-1.2,0,+1.2]` and their weights are `[5,6,5]/16`.
The offset scale uses the *source image* dimensions, so level 1 (4× reduction)
and levels 2/3 (2× reduction) get consistent source-space smoothing. Edges
are clamped to source texel centers. Positive normalized weights preserve a
constant image and order: darkening the input cannot brighten filtered output
before range packing. The CPU reference is `pixel_shader_blur_filter.h`, with
`pixel_shader_blur_filter` CTest.

The output format, per-level nested range encoding, `b1ed` edge treatment,
resource synchronization, and diagnostic readback are unchanged. This remains
an **approximation**, not the exact MilkDrop 2 blur kernel; GPU image contents
will intentionally differ from Stage 12. The extra five bilinear lookups per
output pixel have a GPU cost; test FPS with real presets before treating this
filter as an optimization.

**GPU verification:** keep your previous Stage 12 deterministic `comp:2` PPM
captures as comparison references. Repeat `comp_blur_edge_propagation_reference`
and `comp_blur_edge_propagation_modified` with deterministic replay at frame 60,
using new filenames. First compare the new reference against itself (two runs),
then check `--expect-darkening --spatial-report` on the new same-range pair.
Finally, compare the old and new references with `--expect-difference`: the
only intended rendering change between stages is the downsample kernel.
These are relative feature invariants, not pixel matching against projectM.

## Stage 14 — per-frame EEL q1..q32 in programmable pixel shaders

Shader bodies can read **q1 through q32** as scalar floats in warp and
composite. These values come directly from the preset's live, persistent EEL
registers **after `per_frame` execution**, before the Vulkan draw. Each frame
updates one packed std140 `vec4 shaderQ[8]` array appended to the shared UBO;
there is no need to recompile shaders when a q value changes. The GPU sees
exactly the same preset-level q register state as classic per-pixel equations,
not a separate shader-side accumulator. Values absent from the preset are
zero, non-finite EEL values are sanitized to zero, and finite doubles too
large for GLSL floats are bounded to the finite float range. The values are
**read-only** in the bounded shader subset; assigning to `q1`, redeclaring it
as a local, referencing `q0` or `q33` must trigger stage-local fallback.

Fixture pairs `comp_q1_low/high` and `warp_q32_low/high` differ **only** in
one `per_frame_1` EEL assignment; the dynamic `comp_q1_dynamic` fixture
checks the snapshot at multiple times. This is functional input propagation,
not proof of every preset's correct HLSL behavior. Full Vulkan compilation,
GPU appearance, and renderer layout checks require a workstation build.

```sh
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_q1_low.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_q1_high.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/warp_q32_low.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/warp_q32_high.milk --fps 120
```

For a deterministic *GPU* propagation check, the `warp_q32_low/high` pair
also displays `GetBlur2(uv)` in composite, so the existing `comp:2` blur
readback observes the feedback changes caused by `q32` in the programmable
warp stage. Run each with `MILKDROPVK_DIAGNOSTIC_REPLAY=1`,
`MILKDROPVK_BLUR_CAPTURE=comp:2`, and `MILKDROPVK_BLUR_CAPTURE_FRAME=60`,
writing different PPM paths. Confirm two repeated captures of the same
preset with `--expect-identical`, then compare low/high with
`--expect-difference`. Keep the final GPU status as NOT_VERIFIED until
these calls run successfully on Vulkan hardware.

## Stage 15 — writable UVs and vector-component destinations

The bounded HLSL translator now accepts writes to `uv` (the mutable local
texture coordinate), `ret` (the float3 output), and in-scope declared locals,
including GLSL-compatible component targets: `ret.r = ...`,
`ret.rgb *= float3(...)`, `uv.x += ...`, and `color.rg = float2(...)`.
The right-hand side still uses the existing validated expression subset.

Destination masks must select existing components in the declared vector;
components may appear in any order but **may not repeat** or mix `xyzw`
with `rgba` in one mask. For example, `ret.rr`, `uv.z`, `ret.a`,
`ret.xg`, and scalar-local `.r` writes are rejected before GLSL compilation.
The complete shader stage falls back to the classic path, with a warning,
instead of silently ignoring the write. `uv_orig`, audio/time uniforms,
`q1..q32` and all other built-ins are read-only. The renderer and UBO are
unchanged; `uv` writes are local to the current shader invocation, never
persistent modifications to the preset's EEL or the other shader stage.

The fixture pairs `comp_component_red_low/high`,
`comp_component_rgb_low/high`, and `warp_uv_shift_left/right` each differ in
exactly one `.milk` shader line. Two negative fixtures exercise invalid
swizzles and attempts to modify `uv_orig`. The warp pair also uses the same
`GetBlur2(uv)` composite shader, so the existing deterministic `comp:2`
readback will expose the changed recursive warp input:

```sh
for name in left-a left-b right; do
    variant=left
    [ "$name" = right ] && variant=right
    MILKDROPVK_DIAGNOSTIC_REPLAY=1 \
    MILKDROPVK_BLUR_CAPTURE=comp:2 \
    MILKDROPVK_BLUR_CAPTURE_FRAME=60 \
    MILKDROPVK_BLUR_CAPTURE_PATH="reports/fidelity/uv15-${name}.ppm" \
    ./build/milkdropvk \
      --preset "tests/fixtures/milkdrop/pixel_shaders/warp_uv_shift_${variant}.milk" \
      --fps 120
done
python3 scripts/blur_gpu_compare.py reports/fidelity/uv15-left-a.ppm \
    reports/fidelity/uv15-left-b.ppm --expect-identical
python3 scripts/blur_gpu_compare.py reports/fidelity/uv15-left-a.ppm \
    reports/fidelity/uv15-right.ppm --expect-difference --spatial-report
```

The CPU fixture harness checks production translator acceptance/fallback;
full Vulkan generated-GLSL compilation and actual GPU differences still
require workstation execution. These assertions verify semantic behavior,
not pixel-for-pixel reproduction of original MilkDrop 2.

## Stage 16 — deterministic GPU channel isolation for writable `ret` swizzles

Stage 15's writable `ret.r` / `ret.rgb` translation is now paired with a GPU
verification path. Stage 16 does **not** alter the Vulkan shaders or renderer:
it adds four warp fixtures and a channel-aware extension to the packed Blur 2
readback analyzer. Unlike Stage 15's composite-only fixtures (whose final
presentation is not captured by the blur probe), the new warp fixtures write
individual color channels into recursive feedback, then capture the same
composite Blur 2 image at a deterministic submitted frame.

The two new pairs each differ in exactly one `warp_3` expression:

- `warp_component_red_low` versus `_high`: change only `ret.r *= 0.18` to
  `ret.r *= 0.95`; G and B must remain unchanged apart from up to one
  packed 8-bit quantization level.
- `warp_component_rgb_low` versus `_high`: change only the coefficients of
  `ret.rgb *= float3(...)`; all three channels should change.

The source feedback and all blur range parameters are held identical within
each pair. The underlying input has red, green, and blue shape content.
Same-preset captures should first be verified identical with `--expect-identical`.
For cross-preset comparisons use:

```
python3 scripts/blur_gpu_compare.py \
  reports/fidelity/ret16-red-low.ppm \
  reports/fidelity/ret16-red-high.ppm \
  --channel-report --expect-only-channels r

python3 scripts/blur_gpu_compare.py \
  reports/fidelity/ret16-rgb-low.ppm \
  reports/fidelity/ret16-rgb-high.ppm \
  --channel-report --expect-channels-changed rgb
```

`--channel-tolerance-8bit N` controls the maximum tolerated change for
otherwise-isolated channels (default 1 LSB). The analyzer reports changed
pixel counts, mean absolute byte delta and maximum byte delta independently
for R/G/B. Channel assertions require identical effective blur packing ranges;
they reject *explicitly supplied* unequal decoded ranges. Without ranges,
the user must establish equality from the paired fixtures. These are semantic
channel invariants, **not** screenshot similarity or external reference MAE.
CPU fixture acceptance alone does not validate the GPU result. Actual Vulkan
readback is performed on a workstation running the diagnostic replay mode.

## Stage 17 — deterministic final composite GPU readback

Stage 16 proved writable `ret` channels in the warp-feedback path. The existing
blur capture cannot directly validate presentation-only composite shaders,
because composite writes to the swapchain after feedback and is deliberately
excluded from subsequent recursive frames. Stage 17 adds an **opt-in** GPU
readback of the final swapchain color after composite rendering and before
presentation. This is distinct from `MILKDROPVK_BLUR_CAPTURE`.

Enable with `MILKDROPVK_PRESENT_CAPTURE=1`, optionally setting
`MILKDROPVK_PRESENT_CAPTURE_FRAME=60` and
`MILKDROPVK_PRESENT_CAPTURE_PATH=reports/fidelity/comp-low.ppm`. The captured
P6 file contains normalized **RGB display bytes**, with explicit BGRA-to-RGB
conversion when the Vulkan swapchain uses its common B8G8R8A8 format. The
capture is fence-synchronized, has one staging buffer per in-flight frame
slot, records one selected submitted frame, and is disabled by default.

If the surface does not allow swapchain `TRANSFER_SRC` usage or provides an
unsupported pixel format, the capture **disables itself** without breaking
presentation. Supported formats are R8G8B8A8 or B8G8R8A8 (UNORM/SRGB).
This is a raw swapchain image before the desktop compositor, not a screenshot;
its bytes reflect Vulkan output encoding and are not color-calibrated values.

Use the Stage 15 fixtures to exercise presentation-only color components:

```sh
for mode in red rgb; do
  for variant in low-a low-b high; do
    preset_variant=${variant%%-*}
    MILKDROPVK_DIAGNOSTIC_REPLAY=1 \
    MILKDROPVK_PRESENT_CAPTURE=1 \
    MILKDROPVK_PRESENT_CAPTURE_FRAME=60 \
    MILKDROPVK_PRESENT_CAPTURE_PATH="reports/fidelity/present17-${mode}-${variant}.ppm" \
    ./build/milkdropvk \
      --preset "tests/fixtures/milkdrop/pixel_shaders/comp_component_${mode}_${preset_variant}.milk" \
      --fps 120
  done
 done
```

Check low-a vs low-b with `blur_gpu_compare.py --expect-identical`,
red-low-a vs red-high with `--channel-report --expect-only-channels r`, and
RGB-low-a vs RGB-high with `--channel-report --expect-channels-changed rgb`.
These are functional invariants for controlled fixtures. Other composite
expressions, GPU drivers and window sizes remain separately unverified.

## Stage 18 — GPU verification of live composite q32 and writable UV

Stage 14 exposed EEL `q1..q32` registers to **both** programmable shader
stages, and Stage 15 made local shader `uv` writable. Previous deterministic
GPU checks established these behaviors in the recursive warp path, but the
composite stage was checked only by CPU fixtures. Stage 17's final-swapchain
readback now makes direct composite-stage verification possible.

Stage 18 adds two strictly isolated `.milk` fixture pairs, but **does not
modify the shader translator, GPU uniforms, or Vulkan rendering**:

- `comp_q32_present_low/high.milk` varies only `per_frame_1` (`q32=0.2`
  versus `q32=0.9`). The composite shader uses `ret.r = c.r*q32` with G and B
  left untouched. `--expect-only-channels r` checks that the live EEL
  register reaches the final composite, not just the warp stage.
- `comp_uv_present_left/right.milk` varies only the composite shader's local
  `uv.x` offset (`-0.08` versus `+0.08`), while leaving the feedback image
  unchanged. `--expect-difference` checks that writable UV changes the
  final presentation texture lookup.

For both, run diagnostic replay, capture frame 60 at the same 1600×900
window size, and repeat at least one identical preset. Capture names are
arbitrary as long as each capture uses a separate file path:

```sh
for name in low-a low-b high; do
  variant=${name%%-*}
  MILKDROPVK_DIAGNOSTIC_REPLAY=1 MILKDROPVK_PRESENT_CAPTURE=1 \
  MILKDROPVK_PRESENT_CAPTURE_FRAME=60 \
  MILKDROPVK_PRESENT_CAPTURE_PATH="reports/fidelity/comp18-q32-$name.ppm" \
  ./build/milkdropvk \
    --preset "tests/fixtures/milkdrop/pixel_shaders/comp_q32_present_$variant.milk" \
    --fps 120
done
python3 scripts/blur_gpu_compare.py \
  reports/fidelity/comp18-q32-low-a.ppm \
  reports/fidelity/comp18-q32-low-b.ppm --expect-identical
python3 scripts/blur_gpu_compare.py \
  reports/fidelity/comp18-q32-low-a.ppm \
  reports/fidelity/comp18-q32-high.ppm \
  --channel-report --expect-only-channels r
```

```sh
for name in left-a left-b right; do
  variant=${name%%-*}
  MILKDROPVK_DIAGNOSTIC_REPLAY=1 MILKDROPVK_PRESENT_CAPTURE=1 \
  MILKDROPVK_PRESENT_CAPTURE_FRAME=60 \
  MILKDROPVK_PRESENT_CAPTURE_PATH="reports/fidelity/comp18-uv-$name.ppm" \
  ./build/milkdropvk \
    --preset "tests/fixtures/milkdrop/pixel_shaders/comp_uv_present_$variant.milk" \
    --fps 120
done
python3 scripts/blur_gpu_compare.py \
  reports/fidelity/comp18-uv-left-a.ppm \
  reports/fidelity/comp18-uv-left-b.ppm --expect-identical
python3 scripts/blur_gpu_compare.py \
  reports/fidelity/comp18-uv-left-a.ppm \
  reports/fidelity/comp18-uv-right.ppm \
  --expect-difference --spatial-report
```

Unlike packed blur images, final presentation PPMs contain output RGB bytes;
**do not** supply blur decoding ranges. Both tests are semantic invariants for
these deterministic fixtures, not cross-renderer screenshot similarity scores.
Shader compilation/runtime/pixel evidence must come from the Vulkan workstation.


## Stage 19 — deterministic temporal q32 composite verification

Stage 18 verified static EEL q32 values in the composite stage. The new
`comp_q32_present_temporal.milk` fixture tests whether the **same running
preset** can change its register and have the new value delivered to the
programmable composite without a frame delay. Its only difference from the
static low fixture is `per_frame_1=q32=0.2+0.7*above(time,0.3);`. The
composite stage writes `ret.r=c.r*q32`; only red is affected. Stage 19 is
fixture/test-only: it does not modify the renderer, shader compiler or blur.

The C++ `pixel_shader_q_temporal` test checks EEL updates before and after
the threshold and that a new preset resets q32. For a stronger GPU test,
compare the temporal capture with the matching static low preset at frame 20
and the matching static high preset at frame 60. Both comparisons use the
same deterministic silent-audio, fixed-step clock and window dimensions.
The frame counter is a **submitted-frame number**, not an externally supplied
wall-clock timestamp. Capture `comp_q32_present_temporal` and the appropriate
static preset independently at each frame. The expected invariant is **exact
image equality at matched frames**, not equality across two different frames.
Feedback evolves with time, so do not compare frame 20 to frame 60 directly.

Example for frame 20 (temporal vs static low) and frame 60 (temporal vs
static high), with the existing Stage 17 final presentation readback:

```sh
for frame in 20 60; do
  if [ "$frame" -eq 20 ]; then static=low; else static=high; fi
  for variant in temporal "$static"; do
    MILKDROPVK_DIAGNOSTIC_REPLAY=1 MILKDROPVK_PRESENT_CAPTURE=1 \
    MILKDROPVK_PRESENT_CAPTURE_FRAME="$frame" \
    MILKDROPVK_PRESENT_CAPTURE_PATH="reports/fidelity/q19-${variant}-${frame}.ppm" \
    ./build/milkdropvk \
      --preset "tests/fixtures/milkdrop/pixel_shaders/comp_q32_present_${variant}.milk" \
      --fps 120
  done
done
python3 scripts/blur_gpu_compare.py reports/fidelity/q19-temporal-20.ppm \
  reports/fidelity/q19-low-20.ppm --expect-identical
python3 scripts/blur_gpu_compare.py reports/fidelity/q19-temporal-60.ppm \
  reports/fidelity/q19-high-60.ppm --expect-identical
```

This controls the feedback image and confirms the frame-dependent register
behavior in the final composite. It does not prove arbitrary EEL timing,
frame blending, or reference-renderer pixel fidelity.


## Stage 20 — adjacent-frame temporal q32 transition

Stage 19 established two widely separated temporal snapshots. This diagnostic
fixture tests the **single-frame boundary** and can reveal a one-frame delay in
EEL-to-shader uniform delivery. It is otherwise identical to the existing
`comp_q32_present_low/high` fixtures. Only its `per_frame_1` differs:

```eel
per_frame_1=q32=0.2+0.7*above(time,0.304);
```

At 120 virtual FPS, the capture frame number is one greater than the app's
zero-based `frameIndex`. Thus submitted frame 37 has time `36/120 = 0.300`
seconds (low q32), and frame 38 has time `37/120 ~= 0.30833` seconds (high
q32). Both are **strictly outside** the 0.304-second threshold; this avoids
an ambiguous floating-point equality at `time==threshold`. A CPU test checks
all frames 1..40 against the real fixed-step clock and EEL script state.

To verify GPU output on the Vulkan workstation, compare the new temporal
fixture against the existing static presets **at each matching frame**. The
feedback image evolves every frame; never compare frame 37 directly with 38.

```sh
for frame in 37 38; do
  if [ "$frame" -eq 37 ]; then static=low; else static=high; fi
  for variant in adjacent "$static"; do
    MILKDROPVK_DIAGNOSTIC_REPLAY=1 MILKDROPVK_PRESENT_CAPTURE=1 \
    MILKDROPVK_PRESENT_CAPTURE_FRAME="$frame" \
    MILKDROPVK_PRESENT_CAPTURE_PATH="reports/fidelity/q20-${variant}-${frame}.ppm" \
    ./build/milkdropvk \
      --preset "tests/fixtures/milkdrop/pixel_shaders/comp_q32_present_${variant}.milk" \
      --fps 120
  done
done
python3 scripts/blur_gpu_compare.py reports/fidelity/q20-adjacent-37.ppm \
  reports/fidelity/q20-low-37.ppm --expect-identical
python3 scripts/blur_gpu_compare.py reports/fidelity/q20-adjacent-38.ppm \
  reports/fidelity/q20-high-38.ppm --expect-identical
```

Both equalities must hold. Only the red channel is sensitive to q32 in these
fixtures. No renderer, translation, or `.milk` feature semantics are modified.
This verifies the isolated timing invariant, not reference-renderer fidelity.

## Stage 21 — Multiline shader-body assignments

MilkDrop numbered `comp_N`/`warp_N` entries are concatenated into one shader body.
An expression can span multiple lines before its terminating semicolon (for
example, the three-argument `lerp` in `ORB - Fireworks Sparkle.milk`). The
bounded HLSL translator now accepts a multiline RHS in local initializers and
assignments, without admitting extra statements or unsupported identifiers.
The semicolon-aware statement parser, token validator, and independent
stage-local fallback remain in place.

This stage **does not** add HLSL matrix declarations, `mul`, implicit vector
truncation, or the other unsupported warp features in that preset. The warp
shader will continue to fall back independently; rendering the preset's
custom-wave fireworks also depends on its EEL/audio event behavior. A
successful composite translation does not imply the entire preset is faithful.

## Geiss matrix and automatic shader input support

See [GEISS_SHADER_COMPATIBILITY.md](GEISS_SHADER_COMPATIBILITY.md) for the
new matrix translation, per-preset shader clock, rotation inputs,
regression fixtures and explicit remaining limitations.

## Legacy DDS disk textures

The external texture stage now accepts legacy RGB/RGBA and DXT1/3/5 DDS
files, including DDS volumes and stored mip chains. A declared disk sampler
used with `tex3D` receives a Vulkan 3D image; mismatched file dimensions cause
stage fallback. See [EXTERNAL_TEXTURES.md](EXTERNAL_TEXTURES.md) for formats,
limits and GPU verification. This does not change procedural built-in noise.
