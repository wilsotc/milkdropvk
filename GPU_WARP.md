# MilkDropVK GPU per-pixel EEL offload — experimental

This patch moves `per_pixel_N` evaluation from CPU mesh generation to a
**Vulkan vertex shader** on presets that fit the current EEL subset.

- On preset load, the existing checked EEL expression AST is converted into
  a GLSL vertex shader. No unparsed `.milk` source is inserted into GLSL.
- `glslc` is invoked *once per changed preset shader*, not per frame.
  The runtime needs the Vulkan SDK's `glslc` installed on `PATH` or at the
  path detected by CMake; it also needs the build-directory shader files.
- Each frame uploads a small std140 UBO containing at most 96 per-frame
  variables, the UV limit, and audio state. Vulkan generates grid triangles
  from `gl_VertexIndex` and computes per-pixel UV offsets on the GPU.
- This path does **not** allocate or copy the 18,432 CPU-generated warp-mesh
  vertices per frame at 64×48. Feedback composition, PipeWire, and 1/2/3
  audio geometry are unchanged.
- The CPU EEL path remains the fallback for GPU shader compilation failure,
  unsupported input counts, or missing GPU resources.
- `M`, `L`, `N`, `V`, and `H` remain available. `H` additionally computes a
  CPU reference mesh every 120 frames for diagnosis, so it can create a
  periodic CPU spike. Disable `H` for representative performance tests.

## Performance measurement

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
./build/warp_frame_benchmark presets/starter-mesh.milk
./build/milkdropvk --preset presets/starter-mesh.milk --mesh 64x48
# A/B comparison against the original CPU EEL path:
MILKDROPVK_FORCE_CPU_MESH=1 ./build/milkdropvk --preset presets/starter-mesh.milk --mesh 64x48
```

`warp_frame_benchmark` measures the CPU EEL/mesh time compared with CPU
preparation for the GPU path. It **does not** measure GPU shader time or total
frame latency. Verify on your actual GPU with Vulkan profiler/timestamp queries.

Look for `[mesh] GPU vertex EEL active (shader compiled once)` at startup.
If the program prints `[mesh] glslc failed; CPU fallback enabled`, look at
shader compiler stderr and use the CPU renderer until that is resolved.

## Compatibility and numerical limits

The current project supports a **subset** of EEL, not full NSEEL. The GPU
emitter handles that AST subset, including basic math, conditionals, and
limited functions. It uses 32-bit floating-point GLSL, whereas the existing
CPU evaluator uses doubles; subtle numerical differences are expected.
Expressions and input names are mapped to fixed shader-local variable slots.
There is a 96-variable limit and a 250 KB generated-source limit.

This patch does **not** implement full MilkDrop3 shader/preset parity or GPU
processing for per-frame EEL. Only the per-pixel UV mesh evaluation is
moved to the GPU. A future optimization is indexed grid rendering and a
compiled EEL bytecode or SPIR-V pipeline with asynchronous preset loading.
