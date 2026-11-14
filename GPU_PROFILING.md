# GPU frame-time profiling

The optional performance collector uses core Vulkan 1.1 query pools (no vendor
extensions). It measures five boundaries in a single graphics command buffer:

1. Warp start, immediately before the feedback pass
2. Warp end, after the warp draw but before waveform/shape draws
3. Geometry end, after the feedback render pass ends
4. Composite start, after the color-write to shader-read barrier
5. Composite end, after the swapchain render pass

All timestamps use `BOTTOM_OF_PIPE`; periods are taken from
`VkPhysicalDeviceProperties::limits.timestampPeriod`, and wraparound obeys the
queue family's `timestampValidBits`. Measurements are read back **only after**
waiting for the pre-existing in-flight frame fence, with no query WAIT flag or
additional device idle waits. GPU timings exclude `vkQueuePresentKHR`, waiting
for vblank, and CPU-side update time.

## Enable

```bash
MILKDROPVK_PERF=1 ./build/milkdropvk --preset presets/starter-mesh.milk --mesh 64x48
```

Reports are logged approximately once per second, and the window title shows
measured FPS plus the last available mean GPU frame time. Example:

```text
[perf] FPS=59.9 frame-wall=3.20ms max-wall=4.30ms gpu-ms(warp=0.40 geometry=0.09 barrier=0.05 composite=0.25 total=0.79) samples=60
```

The example values are illustrative, **not** benchmark measurements.
`frame-wall` measures the wall clock from frame-loop start to rendering
submission/presentation return, excluding the explicit sleep used for FPS
pacing. It may include driver or swapchain waits and should not be confused
with CPU execution time. Reported FPS measures completed loop iterations,
including pacing. Query results arrive 1-2 frames after submission.

If the selected device/queue has no timestamp support, or query pools cannot
be allocated, the program still runs and reports FPS with
`gpu=unavailable-or-pending`. No additional GPU instrumentation is active when
`MILKDROPVK_PERF` is not set to `1`.

The `H` mesh diagnostics are independent and can consume considerable CPU.
For reproducible comparisons, keep `H` off. To compare frame throughput,
launch with `--fps 0` temporarily; this removes app pacing, not GPU sync or
presentation mode restrictions. It may increase CPU use dramatically. The
`MILKDROPVK_MAX_FPS` environment variable is still supported when `--fps` is
omitted, with CLI taking precedence.

`gpu_timing_math` exercises timestamp units and counter wraparound without
Vulkan hardware. For a full validation run Vulkan validation layers and test
minimize/resize and `M`, `N`, `1/2/3` modes.
