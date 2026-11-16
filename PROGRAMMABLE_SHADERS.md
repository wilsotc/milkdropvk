# Programmable MilkDrop 2 shaders — Stage 1

This stage implements a **bounded HLSL `shader_body` subset**, not arbitrary
Direct3D/HLSL bytecode or complete MilkDrop 2 shader compatibility.

## Supported `.milk` fields

`warp_1`, `warp_2`, ... and `comp_1`, `comp_2`, ... are assembled in numeric
order into a single `shader_body { ... }`. The INI backtick that precedes each
shader line is removed. These fields no longer count as silently ignored
static settings. Unknown HLSL produces an explicit per-stage warning and the
existing fixed-function pipeline is retained for that stage.

The supported subset includes:

- Local `float`/`float2`/`float3`/`float4` (and `half` aliases) declarations.
- Statements assigning to `ret` or declared locals (`=`, `+=`, `-=`, `*=`, `/=`).
- Float/vector arithmetic, swizzles, and common basic math functions;
  `lerp` → GLSL `mix`, `frac` → `fract`, `saturate` → clamp.
- `tex2D(sampler_main, uv)`, `tex2D(sampler_fw_main, uv)` (bilinear repeat),
  `tex2D(sampler_fc_main, uv)` (bilinear clamp) and `.xyz` etc. swizzles.
- `uv`, `uv_orig`, `rad`, `ang`, `time`, `pi`. In the warp stage, `uv` is
  computed with the existing global warp and optional per-pixel EEL mesh;
  in composite, `uv` refers to the undistorted presentation coordinates.
- Static source compilation via `glslc` on preset change (not per frame).
  A failed GLSL compilation or Vulkan pipeline creation falls back to the
  classic stage without dropping the preset or its other shader.

Each generated fragment uses the existing descriptor layout. The warp fragment
runs **before** waves/shapes/borders and writes into recursive feedback; it
must implement its own decay (the `fDecay` property is not applied implicitly).
The composite fragment samples the **completed current feedback** and writes
only to the swapchain, not the next feedback frame. When a custom composite
shader is active, it replaces the classic fixed-function presentation pass.
The interactive UV diagnostic override still takes precedence over composite.

## Explicit limitations

- **Not** a general HLSL parser: helper functions outside `shader_body`,
  loops, branching, preprocessor macros, matrices, arrays, arbitrary texture
  samplers, blur textures, noise textures, and other resource bindings are not
  supported. Rejected code is reported, not guessed or partially executed.
- Point/nearest samplers (`sampler_pw_main`, `sampler_pc_main`) are not supported.
  `sampler_main` is mapped to bilinear repeat regardless of `bTexWrap`, as in
  MilkDrop 2's shader default. `sampler_fc_main` clamps to half-texel centers.
- Built-in `rad` and `ang` currently use simple normalized UV geometry;
  exact MilkDrop aspect-correct coordinate semantics and additional uniforms
  (`q`, `rand_frame`, `texsize`, beat variables, etc.) are future stages.
- The shader translator output and CPU parser are testable without Vulkan.
  Actual `glslc` and Vulkan pipeline/device behavior must be tested on the
  developer's Manjaro workstation. Existing 107 rendering fixture statuses
  remain `NOT_VERIFIED` until separate GPU tests run.
- The current PNG-feedback format is 8-bit UNORM; this is not high-dynamic-range
  feedback and will saturate output values outside [0,1].

## Isolated functional fixtures

```sh
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/warp_short_trails.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/warp_long_trails.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_unmodified.milk --fps 120
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_green.milk --fps 120
```

The first pair varies only a shader-defined warp decay factor: older shape
trails should persist longer in `warp_long_trails`. The second pair varies
only the composite color multiplier: its green tint must affect display but
**not** the recursive feedback. The fixture objects are intentionally static;
compare relative effects at similar elapsed times, not pixel-exact frames.

`comp_unsupported.milk` verifies that an unknown noise sampler triggers a
warning and classic composite fallback. `warp_and_comp.milk` exercises both
stages simultaneously. The `pixel_shader_translation` C++ test asserts
source-generation invariants and that unsupported syntax is rejected.
