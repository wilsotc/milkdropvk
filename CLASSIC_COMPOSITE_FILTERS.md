# MilkDrop classic nonlinear composite filters

The final Vulkan pass (shaders/composite.frag) applies MilkDrop built-in
postprocessing in this order: gamma, brighten, darken, solarize, invert.
The display pass is separate from the ping-pong feedback texture, so no
presentation effect survives into the next frame.

- `bBrighten` / per-frame `brighten`: `1 - (1 - c)^2`
- `bDarken` / per-frame `darken`: `c*c`
- `bSolarize` / per-frame `solarize`: `2*c*(1-c)`
- `bInvert` / per-frame `invert`: `1-c`

`fGammaAdj` is the earlier `min(1, gamma*c)` operation. All three new
flags are packed into the unused `uvDiagnostic.w` uniform slot (bits
1, 2, 4), without changing the 112-byte Vulkan uniform layout.

This implementation targets the **classic built-in composite**. For a
MilkDrop 2 preset with a custom `comp_` shader, the custom shader must
replace these defaults when implemented; it is not yet supported here.

## Verification

```bash
cmake --build build -j
ctest --test-dir build --output-on-failure
python3 scripts/fixture_compatibility.py --probe build/fixture_probe --output reports/fidelity/fixture-semantics.json
./build/milkdropvk --preset tests/fixtures/milkdrop/compositing/brighten_on.milk --fps 120
```

Compare each `_on.milk` with its `_off.milk` partner. The manifest must
continue reporting `NOT_VERIFIED` until Vulkan rendering has been observed
or captured; passing parser and CPU tests does not certify GPU output.

Classic source evidence: MilkDrop 2 `milkdropfs.cpp` composite sequence,
and supporting descriptions in projectM TV's effects reference. `solarize`
uses the 2*c*(1-c) fixed-function blend, not the common 4*c*(1-c)
alternative. The CPU `classic_composite_test` checks sample output and
operation ordering, including gamma and inversion.
