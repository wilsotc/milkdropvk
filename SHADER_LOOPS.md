# Shader loops and scalar integer counters

Reference: https://www.geisswerks.com/milkdrop/milkdrop_preset_authoring.html
(section 3f, programmable pixel shaders and Shader Model 3). This extends
both warp and composite translation; it does not change renderer resources,
feedback precision, shader model metadata, or HDR presentation.

## Supported subset

- `for (init; condition; step)` and `while (condition)`, including empty for
  clauses, nested loops, single-statement or braced bodies, and helper loops.
- `break` and `continue` target the innermost loop. Native GLSL for loops keep
  the step in the loop header, including after continue. If/else can use a
  single statement or a block, including else-if and nested conditionals.
- Scalar `int` declarations, scalar numeric local prefix/postfix increments
  and decrements as whole statements (and for steps), integer assignment
  conversions and explicit `int(...)` casts. Integer conditions composed of
  integer locals and unsuffixed decimal integers preserve integer literals.
  Nonnegative integer remainder `%` works in these simple conditions and
  integer targets. The subsequent legacy blocks/remainder update lowers floating-point `%` to `md_fmod` outside integer contexts.
- Local declarations in a loop initializer or body do not escape its scope.
  Invalid statements, assignment in a condition, break/continue outside a
  loop and writes to the preset inputs are rejected. Locals still cannot
  shadow an existing local or a protected shader input.

## Execution limit and remaining differences

Each programmable shader invocation that contains loops gets one shared 1024
loop-body-entry budget, including loops nested inside helpers and other loops.
When exhausted, subsequent loop entries are skipped and the shader continues
with the values computed so far. This is a port-specific limit, not a Geiss
requirement. It bounds iterations but does not guarantee real-time performance
or prevent every possible GPU timeout; expensive loop bodies still cost GPU
time. Shaders without loops do not get the budget variable or checks.

The recursive control-flow limit is now sixteen levels; the 128-statement
limit remains. Standalone blocks are supported. This is not a full HLSL type checker: mixed int/float subexpressions,
negative integer remainder, overflow, integer vectors/unsigned types,
bitwise operations, dynamic indexing, arrays, do/while, switch, loop attributes
and multiple for initializers/steps are not fully supported. Integer literals
are preserved in integer assignment/return contexts and simple integer
conditions; elsewhere the established MilkDrop literal promotion is retained.
Explicit casts may be needed at helper calls. GLSL compiler validation is
still required. No claim of full Shader Model 3 compatibility is made.

## Validation

`pixel_shader_control_flow` checks loop generation, scopes, nested branches,
integer literal handling, the iteration guard and rejection of malformed
headers and invalid jumps. `pixel_shader_translation` verifies the fixture
and a warp loop, compiling SPIR-V if glslc is available.

```sh
env -u MILKDROPVK_HDR ./build/milkdropvk \
 --preset tests/fixtures/milkdrop/pixel_shaders/comp_loop_control_flow.milk \
 --fps 120
```

Green means the numerical checks passed: for/while execution, nested loop
breaks, continue and step ordering, helper calls, positive remainder, integer
division, external counter scope and a floating step. Red indicates a failed
check; a shader fallback is not a successful test. No audio or textures needed.
