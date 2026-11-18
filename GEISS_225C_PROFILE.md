# MilkDropVK compatibility contract: Ryan Geiss's MilkDrop 2.25c

**Target:** The last publicly released source baseline attributed to Ryan
Geiss, **MilkDrop 2.25c** (source published May 2013). The original sources,
not projectM, MilkDrop3, or another modern fork, define the scope of preset
semantics. This is a Linux/Vulkan *implementation* of that historical feature
set, not a binary port of the Winamp/DirectX implementation.

Primary sources:
- Ryan Geiss: https://www.geisswerks.com/about_milkdrop.html
- Ryan Geiss's 2.25c source archive and README:
  https://sourceforge.net/projects/milkdrop2/files/
- Ryan Geiss's original preset-authoring guide:
  https://www.geisswerks.com/milkdrop/milkdrop_preset_authoring.html

## Allowed original functionality

- Classic MilkDrop 1.x/2.x feedback and waveform modes **0..7**.
- Four independent custom waves and four custom shapes (slots **0..3**),
  3..100 polygon sides, and up to 1024 shape instances.
- EEL preset init, per-frame, per-pixel/vertex, custom-wave per-point and
  custom-shape code, including the **q1..q32** bridge into pixel shaders.
  Q registers reset to their post-init values before each `per_frame`, while
  ordinary user-defined EEL variables can persist between frames.
- Original MilkDrop 2 HLSL warp and composite shaders, blur/noise textures,
  shape feedback textures, and the original MilkDrop 2 effects.
- Any author's `.milk` preset using the original language; authorship and
  a file's creation date are **not** compatibility criteria.

## Explicitly excluded post-2.25c formats/features

The profile guard rejects:

| Construct | Geiss 2.25c policy |
|---|---|
| `.milk2` double presets; standalone `.shape` / `.wave` | Reject as input |
| Custom wave or shape slot **4 and higher** | Reject preset |
| Built-in waveform mode **8 and higher** | Reject static setting; clamp dynamically assigned modes to 0..7 |
| Static custom shape above **100 sides** | Reject preset |
| Shader inputs **q33 and higher** | Reject preset |
| Later-only `get_fft`, `get_fft_hz`, `sampler_fft`, `mouse` shader inputs | Reject preset |

Extended identifiers inside comments or larger, unrelated identifiers are
not interpreted as extension use. `q33` appearing in an ordinary **EEL
user-defined variable**, as distinct from a MilkDrop 3 shader-register input,
is not itself prohibited: 2.25c allowed user variables with arbitrary names.

Unknown original Winamp metadata fields are still tolerated. **This is not an
exhaustive parser for every possible later extension**; the guard hard-fails
on positively identified extension syntax instead of silently accepting it.
Future work should add documented exclusions only after establishing that the
construct was *not* in Geiss's 2.25c sources. For example, the old sprite
feature and original image textures must **not** be removed just because a
modern fork adds new sprite controls.

## Separation of scope from correctness

This policy is enabled by default in `PresetScript::loadFile()` and
`PresetScript::loadText()` and mirrored in `inspectPresetText()` / the preset
audit. It is **not** a claim of full MilkDrop 2.25c fidelity:

- HLSL is translated by an intentionally bounded subset. Matrix constructors,
  row reads, `mul()`, and automatic rotation inputs now have an implementation;
  original presets can still fall back because of additional unsupported HLSL.
  See [GEISS_SHADER_COMPATIBILITY.md](GEISS_SHADER_COMPATIBILITY.md) for
  remaining gaps and verification status.
- EEL expression completeness, cross-frame variable behavior, audio response,
  GPU feedback, and overlay semantics require additional comparison against
  original 2.25c behavior.
- ProjectM is useful for visual inspection but **not authoritative** when it
  differs from Geiss's original engine.
- The SDL/Vulkan renderer, PipeWire input, Linux platform support, fixed-step
  replay and readback diagnostics are engineering choices, not extensions to
  the `.milk` format. They remain supported.

## Checks

```sh
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
python3 scripts/fixture_compatibility.py --probe build/fixture_probe --quiet
```

`geiss_225c_profile` checks normal 2.25c syntax, later-format rejections,
comment/identifier false positives, and audit integration. The other CTests
and semantic fixture suite protect the existing behavior of allowed presets.

## Optional Vulkan HDR presentation (not a Geiss preset feature)

`MILKDROPVK_HDR=1` can enable scRGB FP16 or HDR10/PQ output on an advertised
HDR Vulkan surface. This optional output transfer is *outside* the original
2.25c preset language and does not change the historical RGBA8 feedback
canvas, per-frame clipping, or shader API. Composite-only overbright colors
may exceed the SDR output range, so disable HDR for faithful 2.25c SDR
reference comparisons. See [HDR_PRESENTATION.md](HDR_PRESENTATION.md).
