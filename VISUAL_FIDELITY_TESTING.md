# MilkDropVK: first visual-fidelity and preset-compatibility test phase

**Do not conflate three different things:**

1. **Syntax/parse acceptance:** `PresetScript::loadText` returns success.
2. **Feature coverage:** A preset may parse but contain unsupported custom waves,
   shapes, shaders, waveform modes or ignored parameters. See the audit warnings.
3. **Visual fidelity:** The image matches MilkDrop's behavior under equivalent audio,
   time, initial state, texture assets and framebuffer history. The audit cannot
   establish this by itself.

## Build and audit a pack of actual presets

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j
ctest --test-dir build --output-on-failure
mkdir -p reports
./build/preset_audit --json reports/preset-audit.json --csv reports/preset-audit.csv presets
```

To use existing community presets, clone a preset pack separately, outside this
repository. For example, the projectM classic/original packs are here:

- https://github.com/projectM-visualizer/presets-milkdrop-original
- https://github.com/projectM-visualizer/presets-projectm-classic

```sh
git clone --depth 1 https://github.com/projectM-visualizer/presets-milkdrop-original.git ../presets-milkdrop-original
./build/preset_audit --json reports/original-audit.json --csv reports/original-audit.csv ../presets-milkdrop-original
```

The audit uses the **actual current `PresetScript` parser**, not a separate imitation
of it. It checks `.milk` files recursively, logs parse failures and conservative
feature flags, and records skipped-feature warnings. `.milk2` is reported as an
unsupported format. It does **not** execute Vulkan, compile generated SPIR-V,
verify textures, or claim a parsed preset looks correct. `gpu_warp_candidate`
means generated GPU source exists, not that the shader compiler succeeded.

JSON statuses: `parsed_no_detected_limitations`, `parsed_subset`, `parse_failed`,
`unsupported_format`. Even `parsed_no_detected_limitations` is only a parser
finding, not an overall compatibility grade. Use `--fail-on-parse` in CI to exit
nonzero when any `.milk` fails to parse or a `.milk2` is encountered.

### Triage order

Start with a small, fixed set: (a) simple per-frame, (b) per-vertex/mesh,
(c) unusual built-in wave modes, (d) custom waves, (e) custom shapes, (f) HLSL
warp and composite shaders, (g) `.milk2`. Audit each group, then launch 1–3
representative presets manually. **Known missing features are not regressions.**

The upstream MilkDrop authoring guide describes custom wave/shape code,
per-frame/per-vertex equations and shader behavior:
https://milkdrop.org/resources/preset-authoring

## Capturing visual evidence

Use MilkDrop3 itself (Windows) as the primary reference for MilkDrop3-specific
features. projectM can be an *additional* reference for classic MilkDrop presets,
but projectM and MilkDrop3 are not guaranteed pixel-identical.

For every test case, record:

| Field | Example |
|---|---|
| Preset | `author - sample.milk` |
| Preset hash | `sha256sum path/to/preset.milk` |
| Audio | File name, sample rate, timestamp/offset |
| Framebuffer size | 1600×900 (content pixels, no window decorations) |
| Target FPS | `--fps 60` |
| State | Fresh application startup; preset loaded once |
| Duration | 5 s and 15 s after preset load |
| Controls | Mesh on, UV view normal, no debug magenta, other overrides disabled |
| Verdict | Good / differs / broken / missing feature / crash |
| Notes | First mismatch and matching reference screenshot |

Normal MilkDropVK rendering uses live PipeWire audio and feedback history. The
[AIPC Venus capture workflow](FIDELITY_CAPTURE.md#native-wayland-capture-on-aipc)
supports fixed steps and WAV replay for the candidate. **Manual and projectM
comparisons are qualitative** because the two renderers have independent audio
analysis, timebases, RNG, and feedback history.

Save images of just the render content (no terminal, title bar or desktop).
Crop reference and candidate to identical pixel dimensions yourself. Then:

```sh
sudo pacman -S --needed python-pillow
python3 scripts/compare_preset_frames.py \
  references/preset01.png captures/preset01.png \
  --out reports/preset01-side-by-side.png \
  --metrics reports/preset01-metrics.json
```

This produces a labeled triptych, amplified pixel-difference view, MAE/RMSE,
mean brightness and near-black ratios. Values are **descriptive**, not an
objective fidelity grade without aligned inputs and state. No automatic resize
or color manipulation of the originals is performed.

## Suggested initial acceptance gates

- All bundled CTest cases continue to pass.
- No `.milk` parser crash or hang in the chosen external preset subset.
- Each unsupported feature is classified instead of counted as full success.
- At least one representative preset for each supported equation mode produces
  stable images at both 60 and 120 FPS, without GPU validation errors.
- Screen captures have matching content resolution, and discrepancies have a
  reproducible preset+audio+configuration case record.
- Only after deterministic replay exists: compare multiple pre-defined frames
  numerically to a reference, with tolerances calibrated against known-good runs.

## Exclusions in this phase

This patch is an **audit/test harness**, not an implementation of custom
waves/shapes, HLSL, double presets or true MilkDrop3 visual equivalence.
