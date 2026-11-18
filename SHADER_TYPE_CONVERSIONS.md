# MilkDrop shader floating-point and assignment conversions

Reference: https://www.geisswerks.com/milkdrop/milkdrop_preset_authoring.html
(section 3f, Intrinsic Instructions, floating-point division).

This increment changes only the translator and validation, not the Vulkan
renderer, preset equations, texture resources or HDR presentation.

- Bare decimal numeric constants are emitted as floating-point GLSL literals
  before arithmetic, including constants inside macro expansions and helpers.
  `1/5` therefore evaluates to 0.2, not integer zero. Scientific notation and
  float suffixes are preserved/normalized. Literal matrix/vector indexing
  remains integral. Explicit integer contexts now have separate handling; see
  [SHADER_LOOPS.md](SHADER_LOOPS.md). Preprocessor conditional arithmetic is unchanged.
- Floating-point scalar swizzle reads are native GLSL 4.50 operations. The
  regression shader checks both `q1.xxx` and `(a+b).rrrr`.
- Typed float/half scalar and vector declarations and assignments (including
  `ret`, `uv`, writable vector members and compound assignments) use explicit
  GLSL constructors to replicate scalar input or retain leading vector
  components on narrowing. Helpers already use typed return constructors.
- Unsupported widening from a smaller non-scalar vector still fails GLSL
  compilation; no arbitrary components are invented. Matrices retain the
  existing representation and arithmetic limitations. Boolean initialization
  uses a bool constructor; general boolean conversion is not implemented.
- Scalar `int` locals and limited integer arithmetic are now supported by the
  loop increment. Bitwise operations, general typed RHS subexpressions,
  implicit conversion of helper/intrinsic arguments and scalar swizzle writes
  remain unsupported. Floating `%` is now lowered to `md_fmod` in non-integer contexts; mixed integer expressions still have limitations. Full expression
  typing remains future work.

## Validation

The existing `pixel_shader_translation` CTest now loads the numerical fixture,
checks generated GLSL for both warp and composite, and compiles it to SPIR-V
when glslc is installed. The fixture exercises scalar splat, vector truncation,
scalar and expression swizzle, decimal division and float suffixes, a helper
return conversion, and writable swizzle compound assignment.

```sh
env -u MILKDROPVK_HDR ./build/milkdropvk \
  --preset tests/fixtures/milkdrop/pixel_shaders/comp_type_conversions.milk \
  --fps 120
```

Green indicates all numerical comparisons passed; red indicates a failed
comparison. Check that the programmable composite shader is active. This test
requires no external textures or music. All existing tests remain registered;
there is no extra CTest target for this increment.
