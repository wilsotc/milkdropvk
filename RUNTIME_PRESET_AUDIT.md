# Runtime preset audit (after SPIR-V compilation)

The offline SPIR-V audit establishes that generated fragment shaders compile.
It cannot establish that Vulkan creates their pipelines, uploads all their
textures or actually selects those pipelines when drawing. This opt-in test
uses the ordinary application and a real graphical Vulkan session.

```sh
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_comparison_masks.milk --fps 60 --audit-frames 8
```

The application uses the existing fixed-step silent-audio capture clock, logs
one record per attempted frame, and exits after the requested number. A
`completed=1` record requires successful command submission, presentation
(or suboptimal presentation with successful recovery) and device idle.
`warp=1` and `composite=1` indicate the actual programmable draw, not simply
successful creation of an unused pipeline. `mesh=gpu/cpu/fullscreen` describes
the selected vertex path. `complete frames=N` records the bounded loop exit;
it does not itself mean every frame succeeded. Normal interactive runs retain
their previous timing and do not wait for device idle each frame.

Using an existing SPIR-V report (absolute local preset paths):

```sh
python3 scripts/runtime_preset_audit.py \
  --spirv-report ~/Downloads/milkdrop-geiss-spirv-v10.json \
  --json ~/Downloads/milkdrop-runtime-v1.json \
  --logs ~/Downloads/milkdrop-runtime-v1-logs \
  --frames 8 --timeout 60
```

The runner launches one process at a time, compares selected shader stages
with authored stages from the report, requires every frame to complete and
requires clean process exit. It retains stdout/stderr and updates the JSON
atomically after each preset. A timeout kills the process group (including a
stuck shader compiler). The two known non-parsed inputs are counted separately.
Use a fresh log directory on each run. The report is a smoke-test result, not
a measurement of FPS, visual correctness, audio responsiveness, complete
feature support or execution of every possible shader branch. No pixel readback
is performed. The app opens a real window for each tested preset.

Options: `--limit N` for a pilot run, `--shader-only` for authored shaders only,
`--texture-dir PATH` for external textures, `--force-cpu-mesh` for an independent
CPU vertex-path run, and `--hdr` to request HDR presentation (negotiated HDR
mode must still be checked in the log). The default run uses SDR and the normal
GPU-eligible mesh path. Missing external assets may prevent a programmable
stage from being selected; the logged texture name distinguishes such a
failure from shader compilation or pipeline creation. Do not run multiple
instances concurrently: the runtime compiler uses shared temporary shader
filenames in the build tree.

The mock-renderer CTest verifies classification, timeout isolation, missing
stage detection and report generation without a GPU. Real Vulkan validation
must be run in the graphical session on the target system.

## Retesting missing assets

The original preset pack excludes its companion texture pack. Obtain it from
https://github.com/projectM-visualizer/presets-milkdrop-texture-pack and set
`--texture-dir` to its `textures` directory (not the repository root).
The audit reports missing/unsupported sampler names and affected stages in
`texture_failures` and aggregates them in `texture_failure_counts`. A texture
failure still fails the authored-stage check; it is not silently treated as
success. The diagnostic does not distinguish missing files from decoder or
upload failures. Fix the assets and rerun the failed subset:

```sh
python3 scripts/runtime_preset_audit.py \
  --spirv-report ~/Downloads/milkdrop-geiss-spirv-v10.json \
  --retry-report ~/Downloads/milkdrop-runtime-v1.json \
  --texture-dir ~/presets-milkdrop-texture-pack/textures \
  --json ~/Downloads/milkdrop-runtime-v2-retry.json \
  --logs ~/Downloads/milkdrop-runtime-v2-retry-logs \
  --frames 8 --timeout 60
```

The retry JSON contains **only** the retested records, not merged prior
results. It records the source report path and candidate count. Pass a
fresh output path and log directory to retain the earlier evidence. For a
single uniform-config collection-wide result, follow a successful retry
with a full audit using the same texture directory and other options.
