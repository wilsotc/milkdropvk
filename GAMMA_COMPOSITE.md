# fGammaAdj Vulkan composite support

Milestone: `.milk` `fGammaAdj` / per-frame `gamma` (alongside `bInvert`).

- `fGammaAdj` is the static `.milk` field; `gamma` is its equation variable.
- Reset per-frame to static value, evaluate EEL and clamp to **[0, 8]**.
- Default is **2.0** (MilkDrop 2). Fixtures explicitly set 1.0 to isolate
  waveform and warp behavior from presentation brightness.
- In the final Vulkan presentation pass, compute
  `result = clamp(result * gamma, 0, 1)` before applying `bInvert`.
  This models MilkDrop's additive redraws, **not** a pow/gamma transfer curve.
  It is mathematically equivalent for non-quantized color channels; 8-bit
  per-pass rounding differences from Direct3D 9 are not a fidelity guarantee.
- `uvDiagnostic.z` carries gamma; `uvDiagnostic.y` carries inversion.
  The uniform block's size/ABI remains unchanged.
- Color corrections must never modify the ping-pong feedback textures.
- The no-preset demo sets gamma to 1.0 for unchanged demo brightness.

## CPU regression

`preset_compatibility_test` asserts static/default/equation/clamping behavior.
The fixture harness checks `gamma_neutral.milk` and `gamma_high.milk`
against fixed CPU expectations using the production PresetScript engine.

## Visual verification on Linux + Vulkan

Build and compare **separately**:

```bash
./build/milkdropvk --preset tests/fixtures/milkdrop/compositing/gamma_neutral.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/compositing/gamma_high.milk --fps 120
```

The same yellow waveform should be brighter at gamma=2 than at gamma=1,
with more saturated highlights. Inverted rendering can be checked with
`invert_off.milk` and `invert_on.milk` (gamma=1 in both).

Status: **CPU semantics tested; GPU final-output behavior NOT_VERIFIED**.
Avoid screenshot-MAE thresholds because of random seeds, frame history,
unsynchronized live audio and renderer-specific timing.

Further classic composite work: video echo, brighten, darken, solarize;
custom `comp_` shaders are a separate larger implementation milestone.
