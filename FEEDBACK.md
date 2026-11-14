# Vulkan framebuffer feedback, milestone 1

This patch is based on the November 14 PipeWire-enabled MilkDropVK archive.
It retains SDL2, PipeWire audio capture, FFT analysis, and the `1`, `2`, `3`
waveform/spectrum rendering modes.

## Frame graph

For each submitted frame:

1. Select feedback image `read` and the other image `write`.
2. **Warp pass**: sample `read`, apply zoom/rotation/decay and a small
   procedural injection, and render into `write`.
3. **Geometry**: draw this frame's wave or spectrum bars into `write`.
4. **Composite pass**: sample `write` and draw to the swapchain image.
5. Only after successful queue submission, swap `read` and `write` indices.

Both images are allocated in device-local memory as `R8G8B8A8_UNORM`, have
color-attachment, sampled, and transfer-destination usage, and start black.
Render-pass external dependencies plus an explicit image memory barrier make
color writes visible to later shader reads. Recreating the swapchain also
recreates the feedback images, framebuffers and graphics pipelines.

These are the *first* procedural feedback shaders. They are not a port of
MilkDrop's DX9 warp/composite shader compilation or `.milk` preset evaluation.

## Build

```bash
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
./build/milkdropvk
```

Shaders are loaded from the absolute build directory encoded by CMake, so
running the executable from another working directory is also supported.

## Controls

- `1`: raw waveform
- `2`: smoothed waveform
- `3`: FFT spectrum bars
- `Q` / `E`: decrease / increase feedback zoom
- `A` / `D`: turn rotation counterclockwise / clockwise
- `Z` / `X`: decrease / increase feedback persistence (decay)
- `F11`: toggle fullscreen
- `Esc`: quit

Zoom range: `0.985 .. 1.035` per frame. Rotation range: `-0.05 .. 0.05`
radians per frame. Decay range: `0.88 .. 0.999`. Defaults are 1.004, 0.002,
and 0.975, respectively. The shader adds a small audio-dependent warp offset.

## Smoke test

1. Start with music playing through the normal PipeWire playback sink.
2. Confirm `[pipewire] stream state: streaming` and the PCM sample log.
3. Press 1, 2, and 3; current audio geometry should be visible.
4. Look for trails accumulating from past waveforms and bar patterns. Try Q/E
   and A/D while playing music; the history should shift/rotate smoothly.
5. Resize or toggle F11; the framebuffer history should clear and rebuild
   without a crash or stale images.

## Known limits

- Feedback history is cleared on resize or swapchain rebuild.
- This uses a single 8-bit RGBA feedback format; HDR/FP16 accumulation is a
  future enhancement.
- Visual feedback is not yet parameterized by actual `.milk` presets.
- A real text renderer is not yet implemented (the overlay is still a stub).
- The actual graphical Vulkan build and runtime must be verified on a Linux
  system with Vulkan, SDL2, PipeWire and `glslc` installed.
