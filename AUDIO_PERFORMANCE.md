# MilkDropVK audio-analysis and frame-pacing optimization

The profiler previously showed `AudioAnalyzer::fft()` consuming approximately
63% of sampled CPU cycles. This change addresses three separate costs:

1. **FFT and Hann window:** Hann weights are computed once in the analyzer
   constructor, not every render frame. When `fftw3f` is available, a persistent
   FFTW float real-to-complex 1024-point plan and its input/output buffers are
   reused for both channels. If FFTW is unavailable, an iterative radix-2
   transform uses precomputed bit-reversal indices and twiddle factors. Neither
   path allocates memory or computes trigonometry during an FFT.
2. **Update rate:** The application polls PipeWire's lock-free sample counter,
   and analyzes only newly captured audio, at most about 60 times per second.
   Other render frames reuse the last `SoundInfo`. If capture stops producing
   frames for 250 ms, it clears the old display data instead of freezing the
   previous waveform. PipeWire's realtime callback is unchanged; it continues
   capturing independently of the render/analysis rate.
3. **CPU usage / frame pacing:** The render loop now defaults to a 60 FPS
   monotonic-clock limiter rather than spinning as fast as possible. Set
   `--fps 120` to match a 120 Hz display, or `--fps 0` for uncapped profiling.
   The legacy `MILKDROPVK_MAX_FPS` environment variable remains supported when
   `--fps` is omitted. This limiter is independent of the audio-analysis limit.

## Manjaro installation

```sh
sudo pacman -S --needed fftw
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
./build/audio_analysis_benchmark
./build/milkdropvk --preset presets/starter-mesh.milk --mesh 64x48
```

CMake reports the audio FFT backend it selects. If FFTW development headers or
pkg-config metadata are missing, the project remains buildable using the
optimized internal radix-2 FFT. For an A/B comparison use a separate build:

```sh
cmake -S . -B build-nofftw -DCMAKE_BUILD_TYPE=Release -DMILKDROPVK_USE_FFTW=OFF
cmake --build build-nofftw --target audio_analysis_benchmark -j
./build-nofftw/audio_analysis_benchmark
./build/audio_analysis_benchmark
```

To compare CPU usage under `perf`, disable the `H` mesh reference diagnostics
before recording. Keep the same resolution, preset, audio input and FPS limit
for both runs. `perf` percentages are relative to the CPU work that remains;
a smaller absolute CPU-time or cycle rate is the important improvement.

The benchmark measures the *standalone stereo analysis*, not GPU execution or
application frame time. This patch does **not** move FFTs to the GPU; small
1024-point FFTs are better suited to this lightweight CPU backend.

### Classic spectrum path

The analyzer performs two additional 1024-point transforms per processed audio
snapshot (one per stereo channel) for uncompressed legacy spectrum amplitude.
The original display FFT and beat-facing normalization are unchanged. The
FFTW path reuses its existing persistent plan and buffers; fallback reuses
its precomputed bit-reversal and twiddle tables. Measure with
`./build/audio_analysis_benchmark` if performance regresses.
