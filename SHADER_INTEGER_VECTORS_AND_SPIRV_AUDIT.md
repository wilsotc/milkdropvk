# Integer vectors and collection-wide fragment compilation

The original collection's v7 CPU audit identified two warp shaders using
`int2 k1 = (texsize.xy*uv)%2;` and a composite shader containing a discarded
arithmetic expression. The translator now supports integer vector storage
(`int2`–`int4` -> `ivec2`–`ivec4`), constructors, helper parameters/returns and
component assignments. The floating remainder is evaluated before conversion
to the integer vector. Integer-only vector expressions use native integer
arithmetic; remainder with nonnegative integer operands is supported. This is
not a complete typed HLSL expression system. Mixed arithmetic and implicit
helper conversions still require SPIR-V and behavioral validation.

Expression statements discard the result, retaining helper-call side effects.
They do not assign the result to `ret`. Invalid token/syntax lists are rejected
by the bounded expression parser. The original files are not modified.

## Numerical fixture

```sh
env -u MILKDROPVK_HDR ./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_integer_vectors.milk --fps 120
```

Green is the expected result; red indicates a failed numerical comparison.
The C++ translation CTest also compiles this fixture with real `glslc` when
available at CMake configuration time.

## Offline collection-wide SPIR-V audit

```sh
python3 scripts/spirv_preset_audit.py \
  --json "$HOME/Downloads/milkdrop-geiss-spirv-v8.json" \
  --jobs 4 \
  "$HOME/presets-milkdrop-original/Milkdrop-Original"
```

Uses the production parser and actual generated GLSL, the same include path,
Vulkan 1.1 fragment target and `-O` flags as the runtime compiler. Each authored
warp stage requires both fullscreen and mesh variants; composite requires its
one variant. Rejections, missing sources, compiler diagnostics, timeouts and
invalid SPIR-V headers are reported separately per variant. Classic presets
are not counted as failed or successful custom shader stages. Exit status 1
means at least one shader preset has not compiled all authored stages; the JSON
is still written. `--keep-work NEW_DIR` retains sources, binaries and the CPU
translation report for debugging. `--glslc PATH` selects the compiler; set it
to the same compiler as the CMake build if necessary.

This is an offline compiler audit, not Vulkan pipeline creation, visual fidelity,
texture availability or HDR feedback validation. The Python integration test
uses a fake compiler to test accounting; it does not claim real compilation.
