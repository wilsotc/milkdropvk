# Linux desktop audio input (PipeWire)

This patch is based on `new-archive.zip` and retains its Vulkan renderer,
shader build, SDL keyboard controls, wave/shape pipelines and host/runtime.

- Install Manjaro development dependencies: `sudo pacman -S --needed cmake pkgconf sdl2 vulkan-headers vulkan-icd-loader shaderc libpipewire`
- Configure and build: `cmake -S . -B build && cmake --build build -j`
- Run: `./build/milkdropvk` from the project root (shader paths currently expect this).
- Run DSP tests: `ctest --test-dir build --output-on-failure`
- Start audio playback through your default sound output. This captures the
  PipeWire sink **monitor**, not microphone input.
- `1`: raw waveform, `2`: smoothed waveform, `3`: spectrum bars;
  `F11`: fullscreen, `Esc`: quit.
- Override the monitor target with `MILKDROPVK_AUDIO_TARGET=<sink-node-name>` if necessary.
  Discover sink nodes with `wpctl status` or `pw-cli ls Node`.
- The stream state can be `streaming` while no samples arrive, e.g., if the
  selected sink is idle or the selected target does not match playback.
- A failure to initialize audio is non-fatal; the window will still open.

The audio callback only writes lock-free packed stereo samples. FFT, smoothing,
waveform extraction and video drawing run outside the PipeWire realtime callback.
This is a standalone renderer scaffold, not yet a MilkDrop preset interpreter.
