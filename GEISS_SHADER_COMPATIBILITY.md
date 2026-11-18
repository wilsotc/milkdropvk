# Geiss 2.25c shader compatibility — matrices and automatic inputs

Specification: https://www.geisswerks.com/milkdrop/milkdrop_preset_authoring.html
(Advanced, Pixel Shaders, Data Types, Intrinsic Instructions and Per-Frame
Shader Inputs). The purpose is preset behavior compatibility, not identical
random sequences or identical screenshots.

## Implemented in this update

- HLSL `floatRxC`/`halfRxC`, where R and C range from 2 to 4, with
  full-component constructors, literal row/component reads and `transpose`.
  Half aliases use full GLSL precision, as before.
- `mul` handles scalar, vector, rectangular matrix and matrix-matrix operands.
  The matrices are represented as their transpose in GLSL, so HLSL
  row-first constructors and indexing have the intended meaning. Each `mul`
  overload reverses the vector/matrix or matrix/matrix order accordingly.
  Do not use GLSL matrix multiplication as a substitute for HLSL componentwise
  `*`; general matrix arithmetic and casts are not fully translated.
- `lum`, `cross`, `rsqrt`, and scalar/vector overloads of `lerp` and `pow`.
- `_qa` through `_qh` expose exactly the same q-register snapshots as q1..q32.
- `rand_preset` changes on successful preset load and is stable until reload.
  Shader time starts at zero on the first frame after load and wraps at 10000 s;
  the EEL clock and global rendering clock are not changed.
- Four sine/cosine roam inputs use the approximate frequencies given in the guide.
- All 24 named rotation inputs are supplied as real orthonormal affine
  transforms, with static, slow, fast, very-fast, ultra-fast and per-frame
  random lifetimes. Their rates and RNG are deterministic semantic equivalents,
  not a verified port of the original random generator or exact rotation rates.
- `progress` is frozen at zero because the current single-preset player has
  no automatic preset duration or transition clock.
- Uniforms use std140 padded columns, with static C++ offsets. HDR mode and
  paper white stay in the existing shaderTiming slots and all recursive
  feedback remains RGBA8. No new `.milk` syntax or change to HDR conversion.

## Validation

Build and run CTest. `pixel_shader_translation` exercises asymmetric and
rectangular matrix source generation, shader inputs and fixture compilation
with glslc when available; `shader_preset_inputs` exercises timing, preset
reload, fixed-seed replay, random lifetimes and rotation orthonormality.

GPU checks (disable HDR for the 8-bit swapchain capture):

```sh
env -u MILKDROPVK_HDR ./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_matrix_semantics.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_rotation_noise.milk --fps 120
```

The first fixture should be solid green (red means a numerical check failed;
black/classic output can mean shader fallback). The second shows an animated
noise slice on the left and a fixed noise slice on the right. R reloads and
changes both transforms. The test does not require audio input.

For numerical readback use the existing presentation probe in SDR mode:

```sh
env -u MILKDROPVK_HDR MILKDROPVK_PRESENT_CAPTURE=1 \
 MILKDROPVK_PRESENT_CAPTURE_FRAME=60 MILKDROPVK_PRESENT_CAPTURE_PATH=/tmp/matrix.ppm \
 ./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_matrix_semantics.milk --fps 120
```

The capture log should show RGB_mean_8bit close to 0,255,0 (small variations
from overlay drawing are possible). If the platform only exposes a 10-bit
SDR format, the current 8-bit capture probe can be disabled by the renderer;
use the visual test instead.

## Remaining work (not certification of full compatibility)

| Area | Remaining work |
|---|---|
| Shader language | General typed expressions, mixed-width expression and argument conversions, matrix componentwise operations and lvalues, casts, broader helper functions and preprocessor expressions (see SHADER_LANGUAGE.md and SHADER_TYPE_CONVERSIONS.md), do/while, switch, arrays, integer vector types and broader control flow (see SHADER_LOOPS.md for bounded for/while support) |
| Automatic shader inputs | Exact mesh polar/hue interpolation and legacy fShader (see SHADER_HUE_POLAR.md); verify original roam and rotation constants against released 2.25c source; timed progress if a timed playlist is added |
| Texture sampling | GPU-check native built-in noise (see BUILTIN_NOISE.md); generate missing disk mip chains, additional DDS formats, verify noise distribution and sampler prefixes for other built-in texture types |
| Preset behavior | Compare EEL scopes, audio and rendering against original 2.25c; authoring/debug controls, preset transitions |
| HDR | Keep original SDR reference path; optional extended-range feedback is a separate enhancement |

CPU tests do not establish actual Vulkan/SPIR-V validity or visual behavior.

See [EXTERNAL_TEXTURES.md](EXTERNAL_TEXTURES.md) for the new disk texture implementation and its limitations.

See [SHADER_LANGUAGE.md](SHADER_LANGUAGE.md) for bounded preprocessing and helper functions.
