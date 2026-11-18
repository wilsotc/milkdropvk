# Opt-in HDR presentation for Ryan Geiss's MilkDrop 2.25c presets

## Authority and historical compatibility

The original MilkDrop preset authoring guide by Ryan Geiss is the source for
`.milk` syntax and pixel-shader semantics:

https://www.geisswerks.com/milkdrop/milkdrop_preset_authoring.html

The **WARP shader** section explicitly states that the internal rendering
canvas holds only **[0,1]**, with **8 bits per color channel**, and clips
values outside that range. The **COMPOSITE shader** section distinguishes
screen-only effects (which do not enter the next frame) and demonstrates
`ret *= 1.8` as overbright presentation.

HDR is **not** an original Geiss-era preset feature. This Vulkan extension
never adds an HDR shader variable, a MilkDrop 3 format, or later preset syntax.
The recursive feedback and blur pyramid remain RGBA8 UNORM and preserve the
original clipping/quantization behavior. Only the final composite output may
exceed 1.0 when the OS and Vulkan driver actually negotiate an HDR surface.

## Enable HDR output

HDR is off by default. In a compositor session with HDR enabled:

```bash
MILKDROPVK_HDR=1 \
MILKDROPVK_HDR_PAPER_WHITE_NITS=200 \
./build/milkdropvk --preset '/path/to/preset.milk' --fps 120
```

- `MILKDROPVK_HDR=1` requests HDR output; all other settings use SDR.
- `MILKDROPVK_HDR_PAPER_WHITE_NITS=200` sets the luminance for a shader
  output of `1.0` (valid range: 80–400 nits; default 200).
- The renderer attempts **scRGB linear FP16** (`R16G16B16A16_SFLOAT` /
  `EXTENDED_SRGB_LINEAR_EXT`), then **HDR10 10-bit BT.2020/PQ**
  (`A2B10G10R10_UNORM_PACK32` or `A2R10G10B10_UNORM_PACK32` /
  `HDR10_ST2084_EXT`). It picks only modes advertised by the actual
  Vulkan window surface, with `VK_EXT_swapchain_colorspace` enabled when
  available.
- If no HDR mode is available, or HDR swapchain creation fails, it logs
  `[hdr] presentation: SDR fallback ...` and continues in SDR.
- scRGB encodes *linear* Rec.709 color at 80 nits per unit. HDR10 encodes
  *absolute luminance* with SMPTE ST 2084 (PQ), converting linear Rec.709
  primaries into Rec.2020 primaries before encoding.
- If only an SRGB-format SDR attachment is available, the shader supplies
  linear values and Vulkan performs the final sRGB transfer.
- HDR metadata, monitor calibration, and operating-system HDR configuration
  remain controlled by the driver/compositor. This switch cannot turn a
  non-HDR screen into an HDR screen.

## Expected visual difference

With HDR enabled, composite-only values above 1.0 are retained as highlight
headroom. Such values saturate to white in original MilkDrop 2.25c SDR.
The opt-in result can therefore appear **different** from Geiss's SDR output.
The relationship between the original display-referred pixel values and HDR
absolute luminance is a configurable artistic mapping, not a historical
colorimetric calibration.

The original feedback still clips `ret` to 0..1. In particular, HDR mode does
**not** imply a full FP16 recursive feedback canvas, does not remove historical
8-bit feedback darkening behavior, and does not change blur-range decoding.

## Diagnostics and tests

- `ctest --test-dir build --output-on-failure` includes `hdr_present_math`
  testing scRGB scaling, sRGB EOTF, BT.2020/PQ encoding, super-white
  headroom, and default SDR clipping.
- `pixel_shader_translation` additionally verifies a Geiss-style overbright
  composite shader and its SPIR-V compilation (when `glslc` is available).
- Stage 17's PPM presentation capture is currently supported for **8-bit
  RGBA/BGRA only**. With an HDR10 10-bit or scRGB FP16 swapchain it logs
  unsupported capture and disables that diagnostic; it does not incorrectly
  label packed HDR output as SDR RGB bytes.
- To compare original MilkDrop SDR appearance, leave `MILKDROPVK_HDR` unset.

## Visual overbright smoke test

The bundled Geiss-era synthetic fixture draws a filled colored shape and
multiplies its composite shader output by 1.8; it deliberately does not
change recursive feedback. Compare the SDR default and opt-in HDR runs:

```bash
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/hdr_overbright_composite.milk --fps 120
MILKDROPVK_HDR=1 ./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/hdr_overbright_composite.milk --fps 120
```

Look for `[hdr] presentation: scRGB linear FP16` or
`[hdr] presentation: HDR10 BT.2020 PQ` in the second run. If it says
`SDR fallback`, your current window surface does not support HDR output, and
you should **not** expect the second run to look different.

## Compatibility hardening

Classic gamma-only composite output may retain superwhite values in HDR.
When any original brighten/darken/solarize/invert filter is active, gamma
output is saturated before those filters, exactly as in SDR. Applying these
bounded filters to superwhite input would otherwise reverse or distort them.
Programmable composite shaders retain their own explicit arithmetic.

SDR fallback accepts only supported sRGB-nonlinear surface pairs (including
10-bit UNORM); an HDR-only or unknown surface is rejected rather than receiving
incorrectly encoded SDR pixels. The signed HLSL `fmod` intrinsic also now uses
truncation rather than GLSL's floor-based `mod`, in both warp and composite.
