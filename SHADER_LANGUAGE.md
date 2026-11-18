# HLSL preprocessing and helper functions

Reference: https://www.geisswerks.com/milkdrop/milkdrop_preset_authoring.html
(section 3f, Pixel Shader Reference, Preprocessor). This increment continues
from the DDS texture patch. It does not change the renderer or HDR path.

## Supported syntax

- Object-like and function-like `#define`, `#undef`, nested `#if`, `#ifdef`,
  `#ifndef`, `#elif`, `#else`, `#endif`. Conditional expressions support
  decimal integer literals (up to 18 digits), `defined`, undefined identifiers
  as zero, parentheses, unary `!`, `+`, `-`, comparisons and `&&`/`||`.
- Numbered `.milk` shader lines preserve macro order, including multiline
  function calls and simple backslash continuations. Inactive branches are
  removed before texture discovery and HLSL translation.
- Nonrecursive, value-parameter helper functions preceding `shader_body`.
  Scalar/vector/rectangular matrix return and argument types use the existing
  translator types. Helpers may call earlier helpers, read frame inputs,
  sample named textures and use GetBlur1/2/3. The shader body can call them.
- Existing local declarations, assignments, if/else and return
  expressions work within helpers. Frame inputs remain read-only; helper
  parameters are copied, not inout arguments.
- Texture and blur dependency discovery includes helper bodies so the renderer
  allocates the necessary resources. This is conservative (unused helper
  functions may still request resources).

The preprocessor is bounded and in-memory; no includes or host execution.
It rejects expansion cycles, excessive nesting, malformed directives,
unsupported operators, stringification/token-pasting, quoted replacement
text and mismatched macro arguments. The shader translator still rejects
unsupported syntax and preserves independent stage fallback.

## Not yet supported

This is not a complete HLSL compiler or C preprocessor. Remaining gaps include
integer arithmetic/bitwise/ternary in #if, hexadecimal/octal and suffixed
preprocessor integers, variadic macros, macro alias rescanning across expansion
boundaries, overloaded/forward-declared/recursive helpers, global user-defined
variables, in/out parameters, void helpers, arrays, conversions in
mixed-width subexpressions and helper call arguments, broader integer types and
operators, matrix componentwise arithmetic and scalar swizzle writes. Bounded
for/while loops and scalar int support are documented in [SHADER_LOOPS.md](SHADER_LOOPS.md). See
[SHADER_TYPE_CONVERSIONS.md](SHADER_TYPE_CONVERSIONS.md) for explicit assignment
conversions, scalar swizzle reads and floating-point decimal literal arithmetic. The GLSL compiler
still validates argument/return types and control flow; successful translation
alone is not proof of valid GPU code.

## Tests

`shader_language` tests macro expansion, branch selection, rejection, helper
function emission, uniform initialization, texture discovery and blur requests.
`pixel_shader_translation` also loads the new .milk fixture, and when glslc is
available compiles the generated composite and warp code to SPIR-V.

```sh
env -u MILKDROPVK_HDR ./build/milkdropvk \
  --preset tests/fixtures/milkdrop/pixel_shaders/comp_helper_preprocessor.milk \
  --fps 120
```

The fixture checks macro arguments (including across numbered lines), #elif,
#undef, previously declared helpers, branch execution and q1 access. Green
means all numerical checks passed; red means at least one failed. Shader
fallback is indicated by the diagnostic log. The fixture requires no external
assets or audio. Repeat under HDR if desired; the original RGBA8 feedback
pipeline remains unchanged.
