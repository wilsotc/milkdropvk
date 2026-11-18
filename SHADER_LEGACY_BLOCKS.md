# Geiss compatibility: legacy blocks and remainder

The original collection audit v5 reported 35 rejected stages (21 warp,
14 composite). This increment addresses several reported syntax categories,
not a claim that all 35 are fixed.

- Standalone `{ ... }` blocks create a lexical scope with the same name and
  const restoration as control-flow bodies. Empty prelude statements are
  ignored. The nesting limit is sixteen levels; the existing statement
  and loop iteration budgets remain unchanged.
- Floating/scalar-vector `%` in floating expression contexts is lowered to
  the established signed `md_fmod` overloads. The lowering uses multiplicative
  precedence, left associativity, and preserves parentheses, function calls,
  unary signs, ternaries and swizzles. The existing simple integer paths keep
  integer `%`. General mixed-type subexpressions and integer vectors still
  require a typed translator; matrix remainder and `%=` are not implemented.
- `sampler2D` and `sampler3D` declarations use the same descriptor path as
  `sampler`. Declared dimensions must agree with sampling calls and known
  built-in dimensions. Disk texture data is not changed.
- `hue_shader` is a writable composite invocation-local value, including
  component writes and helper writes. It remains unavailable in warp.
- The DirectX 9 profile accepts legacy `double`, `double1` through `double4`
  spellings as single-precision aliases, not native 64-bit arithmetic.
  This is a compatibility approximation for original presets, not modern
  HLSL double-precision support.

## Validation

`pixel_shader_translation` loads both stages of the new fixture and compiles
with glslc when the developer toolchain exposes it. The tests also exercise
precedence, invalid remainder expressions, scope escape, invalid sampler
sampling dimensions, and retained warp hue rejection.

```sh
env -u MILKDROPVK_HDR ./build/milkdropvk \
  --preset tests/fixtures/milkdrop/pixel_shaders/comp_legacy_blocks_remainder.milk \
  --fps 120
```

Green means the numerical comparisons passed; red means a comparison failed.
Both programmable stages should activate, along with the built-in volume
texture. No external assets or music are required. The fixture samples the
same deterministic volume texel used in the native-noise regression test.
The test count remains unchanged.

References: original Geiss authoring guide and Microsoft HLSL fmod reference.
