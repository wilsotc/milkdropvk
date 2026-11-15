# Minimal MilkDrop compatibility fixtures

These **synthetic, diagnostic** `.milk` presets are intended to isolate individual
settings or equation phases when comparing projectMSDL and MilkDropVK. They are
not claims that MilkDropVK implements every feature. All cases have a fixed,
otherwise identical 31-field baseline, and the manifest uses the existing
`fidelity_capture.py` `selected`/`group`/`path` format.

Use the project root as your working directory. First verify the suite paths:

```sh
python3 scripts/fidelity_capture.py suite \
  --cases tests/fixtures/milkdrop/cases.json \
  --groups baseline,builtin_wave_modes \
  --max-cases 9 --dry-run
```

Then validate **one case at a time** until reference selection is automated.
The legacy projectMSDL build on the development workstation required
`Preset Duration = 5` in the isolated `config.inp` rather than 3600. The
current harness does **not** expose this as a CLI option: make the tested,
reversible local change to `scripts/fidelity_capture.py` first if your version
still needs it. Do not assume the default run will load projectM presets.

```sh
python3 scripts/fidelity_capture.py suite \
  --cases tests/fixtures/milkdrop/cases.json \
  --groups baseline --max-cases 1 \
  --audio reports/fidelity/reference-audio.wav \
  --output reports/fidelity/minimal-baseline \
  --times 2,5,10 --fps 60 --mesh 64x48 \
  --projectm-backend legacy --reference-navigation manual
```

Enter `YES` **only** after F3 displays the expected preset name; lock the
preset in projectMSDL before capturing. Generated captures should go under
ignored `reports/fidelity/`, not into `tests/fixtures/`.

Additional group names: `waveform_style`, `feedback`, `equations`,
`compositing`. The harness defaults to `--groups baseline,builtin_wave_modes`
and `--max-cases 4`; specify both when testing other groups.

`fDecay`, zoom, rotation and wrap tests rely on the same waveform being drawn
into feedback each frame. `texwrap_*` use `zoom=0.93` in **both** cases so the
wrap state is the only difference. Equation probes use a single EEL statement
and intentionally contrast identity against non-identity transforms.

`fGammaAdj` and `bInvert` are now implemented in the Vulkan presentation
composite (gamma then inversion). Both remain **NOT_VERIFIED** for Vulkan visual
output until tested on a GPU. All eight classic waveform modes (0–7) have
CPU-tested geometry; GPU output has not been certified for any mode.
These fixtures are regression diagnostics, not pixel-perfect certification.

For paired feature analysis, compare the effect of each toggle **within**
projectM and then **within** MilkDropVK. Compare those effects; do not rely
solely on raw cross-renderer MAE because timing, input audio buffers and
feedback history can differ.

The fixtures are intentionally small: keep every test focused on a single
control rather than porting the authoring pack wholesale.

## Functional semantics regression suite (no screenshot matching)

`cases.json` contains `semantic_expectations` for all 32 fixtures and an explicit
`rendering_status` for each. The same manifest remains accepted by
`fidelity_capture.py` because the additional properties are descriptive.

After configuring and building MilkDropVK:

```sh
cmake --build build -j
ctest --test-dir build -R 'fixture_(semantics|compatibility_harness)' --output-on-failure
python3 scripts/fixture_compatibility.py \
  --probe build/fixture_probe \
  --output reports/fidelity/fixture-semantics.json
```

The probe loads each `.milk` through **production** `PresetScript`, advances
its EEL per-frame evaluator at specified times using silence, and reads
`PresetFeedback`. It also evaluates CPU per-pixel mesh offsets and
silent wave geometry for all eight classic modes (0–7). The Python harness checks the manually authored
expected state, floating-point tolerances, and fixture pairs (only their target
property may change). The report is machine-readable JSON.

A passing CPU fixture means that **the measured CPU-side behavior** matches
its expectation. It does **not** establish Vulkan rendering fidelity:
`KNOWN_UNSUPPORTED` identifies documented gaps; `NOT_VERIFIED` means no GPU
rendering assertion was run. Test captures using the existing projectM harness
when appropriate, but use them for exploratory visual behavior, not as MAE
pass/fail acceptance gates.

To exercise a regression, change an expectation such as `feedback.decay` in
`cases.json` and rerun `fixture_compatibility.py`. It must fail with a concrete
expected-versus-actual diagnostic. Never derive the expected value from the
same runtime result being tested.
