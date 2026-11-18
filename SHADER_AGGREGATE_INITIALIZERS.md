# Geiss compatibility: aggregate initialization and raw blur sampling

Audit v6 reported 19 rejected authored shader stages in 16 presets. Three
frequent patterns are flat brace-initialized matrices (e.g. ORB Acid Lamp),
fixed constant lookup arrays (e.g. ORB Planetary Alignment and Quicksand Lab),
and direct blur sampler reads (Geiss Blur Mix 3).

- Flat matrix initializer lists are converted to HLSL constructors before
  parsing. Exactly rows * columns scalar expressions are required. The
  existing transposed GLSL representation preserves HLSL row order.
- Global `const float[N]` and `const float2/3/4[N]` (including half spellings)
  support flat scalar arithmetic initializers, at most 128 elements, and
  read-only accesses with either literal or local-variable indices. Invalid
  literal indices fail translation. Dynamic indices are clamped to the array
  bounds for safety; valid indices are unchanged. Mutable arrays, nested
  aggregates, general index expressions and array parameters are not supported.
- `output`, `input` and `sample` locals are renamed to avoid GLSL reserved
  names without changing HLSL scope or helper behavior.
- `tex2D(sampler_blur1/2/3,uv)` reads the packed RGBA8 texture, whereas
  `GetBlur1/2/3(uv)` returns decoded RGB. The translator schedules the required
  stage-specific blur pyramid even when only a direct sampler is used.
- HDR presentation and the original RGBA8 feedback canvas are unchanged.

Validation: `comp_aggregate_initializers.milk` checks both matrix operand
orders, flat initialization, constant lookup arrays, helper reads, and raw
blur range decode at the center. The pixel_shader_translation test compiles
both fixture stages using glslc when configured. The CPU fixture manifest
also checks both stages and their blur dependency. Original preset translation
coverage must be measured with the new audit; translation alone does not
establish SPIR-V compilation or rendering equivalence.
