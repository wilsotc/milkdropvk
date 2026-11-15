# MilkDropVK visual fidelity: feature-aware audit

This patch improves **feature detection and test selection**, not rendering.
It does not make MilkDropVK render custom waves, shapes, shader effects, or
unimplemented built-in waveform modes. `parsed_subset` still means the parser
accepted the file while some runtime features may be missing.

## Re-audit the original collection

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
mkdir -p reports
./build/preset_audit \
  --json reports/milkdrop-original-feature-v3.json \
  --csv reports/milkdrop-original-feature-v3.csv \
  "$HOME/presets-milkdrop-original/Milkdrop-Original"
```

The JSON schema is now version 2. Existing summary keys remain, but custom
wave/shape presence is explicitly **not** interpreted as active usage.

The JSON `features.wave_usage` and `features.shape_usage` objects provide:

- `slots_defined`: distinct numbered custom slots encountered in this file,
  including default, disabled template entries;
- `slots_enabled_static`: slots with numeric, nonzero `*_enabled` fields;
- `slots_potentially_dynamic`: slots with nonnumeric `*_enabled` fields or
  custom EEL code that syntactically assigns to `enabled`;
- `slots_scripted`: slots with non-commented `init`, `per_frame`, or `per_point`
  custom EEL fields, even when the slot starts disabled.

The corresponding summary keys, e.g. `custom_shapes_enabled_static`, count
**presets** containing any such slot. `shape_slots_enabled_static` counts
**slots**. A statically enabled slot can later be disabled by EEL; this audit
cannot prove runtime visibility. A scripted slot can remain disabled. An
unrecognized dynamic enable expression may also be missed.

`warp_shader_code` and `composite_shader_code` are detected separately from
numbered shader chunks containing non-comment text. They are only presence
checks, not HLSL compilation checks.

Some defaults, overlay settings, motion-vector fields, and other classic
MilkDrop rendering options are still ignored by MilkDropVK. Audit status
therefore does not establish visual fidelity.

## Pick feature-stratified comparison cases

```bash
python3 scripts/select_preset_fidelity_cases.py \
  reports/milkdrop-original-feature-v3.json \
  --per-group 2 \
  --output reports/visual-test-cases.json
```

This selects up to two real presets each from seven groups: basic feedback,
nondefault built-in waveform modes, custom waves, custom shapes, combined
geometry, shader-only, and complex mixed effects. Some groups may be empty.
Selections favor GPU-warp candidates where present and minimize warning counts.
The script prints ready-to-copy commands, quoting filenames with spaces.

For a meaningful comparison, use the **same preset, resolution, audio track,
frame time, FFT inputs, and initial feedback state** in the reference and
MilkDropVK. The existing image comparison helper can then compare captured
frames:

```bash
python3 scripts/compare_preset_frames.py \
  references/preset.png captures/preset.png \
  --out reports/preset-comparison.png \
  --metrics reports/preset-metrics.json
```

Until deterministic audio replay, fixed-time rendering, random seeds, and
frame capture are implemented, the pixel metrics are **diagnostic**, not a
fidelity pass/fail score.

## Why this patch matters

The earlier 552-preset audit counted 426 files as having custom waves **and**
426 as having custom shapes. MilkDrop preset files commonly embed all four
built-in custom-wave and custom-shape slots even if each is disabled. Counting
these saved fields as active effects biases the feature implementation plan.

The uploaded 85-preset failure archive demonstrates the difference:

| Measure | Custom waves | Custom shapes |
|---|---:|---:|
| Presets containing defined slots | 36 | 36 |
| Presets with statically enabled slots | 12 | 26 |
| Presets containing custom EEL fields | 21 | 30 |

These are **only the 85 archived presets**, not an estimate for the full 552.
Use the new report to get the real full-collection numbers.
