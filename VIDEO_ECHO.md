# Classic video echo — Vulkan presentation pass

Adds MilkDrop 1/2 built-in video echo (`fVideoEchoAlpha`, `fVideoEchoZoom`,
`nVideoEchoOrientation`) and their dynamic EEL names `echo_alpha`,
`echo_zoom`, `echo_orient`.

## Implementation

The composite fragment samples the **current completed feedback image** twice:
first at `vUV`, and, when alpha > 0.001, at
`0.5 + (flip(vUV) - 0.5)/echo_zoom`. It mixes both samples with `echo_alpha`
**before** additive gamma, brighten, darken, solarize, and invert. No image
copy or second Vulkan FBO is needed: both reads sample the same texture and
the output goes directly to the swapchain. Video echo therefore **never enters
recursive feedback history**.

EEL state resets to initialized defaults every frame and is reevaluated.
Alpha is clamped to `[0,1]`, zoom `[0.001,1000]`. Orientation is truncated
and uses signed modulo-four: bit 0 horizontal flip, values 2 and 3 vertical
flip, negative odd values horizontal-only. Normal case (orientation 0 and
zoom 1) produces the identity mapping. The existing current-frame sampler
uses clamp-to-border for UVs outside `[0,1]` (test with zoom 0.5).

`GlobalUniforms` gains a final `vec4 echoParams` at offset 112; total std140
size increases from 112 to **128** bytes. Shared shader declarations gain
the same field and the Vulkan uniform range/allocation updates via `sizeof`.

## Functional validation

- `video_echo_math_test`: UV reflection/zoom, signed orientation normalization,
  echo threshold, and color blending, with exact CPU invariants.
- `preset_compatibility_test`: static aliases, default state, clamp, dynamic EEL.
- Ten new `.milk` fixtures: alpha pair, zoom pair, orientation 0/1 pair,
  orientation 2/3 pair, zoom-out edge case, dynamic switching fixture.
- `fixture_compatibility.py`: pair isolation + production state probe.
- No claim is made about pixel fidelity or GPU output: the ten fixtures start
  `not_verified` by design.

## Manual GPU checks

```
./build/milkdropvk --preset tests/fixtures/milkdrop/compositing/echo_alpha_off.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/compositing/echo_alpha_on.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/compositing/echo_zoom_1x.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/compositing/echo_zoom_2x.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/compositing/echo_orientation_horizontal.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/compositing/echo_orientation_vertical.milk --fps 120
```

For the alpha pair, zoom is fixed at 2: alpha 0 is a no-op, while
alpha 0.65 blends a larger image. The `echo_zoom_1x` fixture at alpha 0.65
is an identity control; `echo_zoom_2x` changes only zoom. Orientation modes
reflect the second image. Audio and frame phase vary between manual runs. Verify semantic
invariants with deterministic samples rather than pixel equality across runs.

Custom `comp_` HLSL shaders are still outside the current implementation.
