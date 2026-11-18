# Warp mesh diagnostics — Stage 2

Baseline: MilkDropVK per-pixel mesh patch, preserving PipeWire and Vulkan feedback.

## Controls

| Key | Action |
|---|---|
| M | Compare preset per-pixel mesh with uniform/global warp (on/off). Existing feedback trails remain until they decay. |
| V | Toggle 64x48 (or `--mesh COLSxROWS`) destination tessellation grid. The grid is composited *after* feedback, so it does not accumulate. Destination geometry remains rectangular by design; source UVs may fold. |
| B | Cycle UV addressing: original **black border**; **clamp to edge**; **repeat**. The last mode uses a dedicated repeat sampler so filtering works at the seam. |
| L | Cycle maximum per-node UV offset: original 4.0 (effectively unlimited), 0.15, 0.30, 0.60. This limits displacement, **not** guaranteed foldover prevention. |
| H | Toggle CPU mesh diagnostics every 120 frames (not GPU timing). |
| 1 / 2 / 3 | Existing waveform / smoothed waveform / FFT bars. |
| Q / E, A / D, Z / X | Existing zoom / rotate / feedback decay. |
| R, F11, Esc | Existing preset reload / fullscreen / quit. |

## Log interpretation

`[mesh] cpu=..ms nodes=.. outside=.. reversed=.. degenerate=.. maxOffset=..`

- `outside`: vertices whose *source UV* is outside [0,1], before sampling policy.
- `reversed`: source-mapping triangles with negative signed Jacobian. The output geometry itself is a regular grid. A reversed source-UV mapping can be intentional; it isn't necessarily a GPU triangle failure.
- `degenerate`: triangles with near-zero signed mapping area (threshold 1e-9).
- `maxOffset`: largest per-pixel deviation from the CPU per-frame transform. Keyboard adjustments modify the GPU global transform and are not included in CPU foldover counts.
- `cpu`: CPU script + mesh generation time per sampled frame. No Vulkan GPU timestamps are read in this patch.

### A/B test

1. Load `--preset presets/starter-mesh.milk --mesh 64x48`.
2. Use `M` to disable local EEL and compare to the global-only mesh; trail history may require a few seconds to settle.
3. Use `B` to distinguish UV out-of-range black borders from stretching or wrapping. Black areas may also be genuine zero-valued feedback; they do not automatically indicate failed rendering.
4. Use `L` to test whether smaller per-pixel displacement reduces foldovers and black regions.
5. Use `V` for output mesh-cell diagnostics and `H` for source-UV foldover statistics.

GPU timing, numerical equivalence to MilkDrop3's native warp, and shader-model/HLSL preset parity are still pending.
