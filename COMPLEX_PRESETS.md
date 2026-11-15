# MilkDrop `.milk` compatibility (incremental stage)

This patch expands **classic preset equation parsing** and keeps the existing
Vulkan feedback renderer and GPU EEL warp path. It is not full MilkDrop 3.

## Newly supported

- `per_vertex_N` is accepted as the classic alias of `per_pixel_N`.
- Case-insensitive `[preset00]`, UTF-8 BOM, numbered EEL lines.
- EEL `^` (right-associative exponent), `?:` (lazy conditional), `%=`.
- `frac`, `invsqrt`, `mod`/`fmod`, `sigmoid`, `step`, `mix`/`lerp`,
  `smoothstep`, CPU `rand`/`randint`, `assign`, `exec2`, `exec3`.
- Supported pure per-pixel expressions compile to the existing GPU vertex path.
  Side-effectful or stateful per-pixel functions explicitly select CPU fallback.
- Classic static keys `fWaveScale`, `fWaveSmoothing`, `nWaveMode`,
  `wave_x`, `wave_y`, plus existing decay/warp/wave color aliases.
- The simple waveform line honors `wave_x`, `wave_y`, `wave_scale`, and
  `wave_smoothing` (a bounded running-neighbor average).

## Not supported yet

- True native `nWaveMode` geometry variants, custom waves/shapes and their
  per-point/per-instance EEL, HLSL warp/composite shader blocks, blur/video
  echo, and many classic color/border effects. Unsupported keys emit warnings.
- This is still an EEL subset, not NSEEL. CPU/GPU math differs in precision.
- `wave_mode` is parsed but visualized as the existing single line; distinct
  MilkDrop modes still require their native shape/math implementations.
- CPU `rand` state is deterministic per program variable map; the CPU warp
  fallback derives a per-vertex/per-frame seed. It is not the original NSEEL
  random-number sequence. Per-pixel stateful functions do not execute on the GPU.

## Try the bundled compatibility demo

```sh
./build/milkdropvk --preset presets/starter-classic-compat.milk --mesh 64x48 --fps 120
```

The demo uses `per_vertex_N`, conditional expressions and common classic
waveform keys. It is original test content, not a distributed third-party
preset.

## Tests

`ctest --test-dir build --output-on-failure` now includes `preset_compatibility`.
The new test uses original synthetic fixtures written to exercise common
classic `.milk` constructs; it does not claim visual equivalence with MilkDrop3.
