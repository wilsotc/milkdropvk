# MilkDropVK visual-fidelity capture

## Native Wayland capture on AIPC

Use `scripts/fidelity_capture.py venus` for GPU framebuffer readback on AIPC.
It checks that SDL used native Wayland and the application selected the Venus
driver backed by a hardware GPU. It checks successful render and present
records through the requested frame, rejects a mid-run resize, and reads the
1600×900 SDR swapchain image directly through Vulkan. PNGs, frame logs, input
and output hashes, timing, and the selected shader pipelines are saved together.

The command needs Python with Pillow. `--headless` starts a private GNOME
Wayland compositor with a 1920×1080 virtual monitor and private session bus. The
larger monitor leaves room for the complete 1600×900 client area. Omit
`--headless` from an existing Wayland session with room for that window. Use a
fresh output directory for each run. Run cases serially when they share a build
directory because the runtime shader compiler writes shared temporary files.
On AIPC, `build-aipc` is a convenient separate build directory.

```bash
cmake -S . -B build-aipc -G Ninja
cmake --build build-aipc -j 6
ctest --test-dir build-aipc --output-on-failure

python3 scripts/fidelity_capture.py audio --duration 24 \
  --output reports/fidelity/reference-audio.wav

pack="$HOME/presets-milkdrop-original/Milkdrop-Original"
audio=reports/fidelity/reference-audio.wav
python3 scripts/fidelity_capture.py venus --headless \
  --milkdropvk-bin ./build-aipc/milkdropvk \
  --preset "$pack/Aderrasi - Contortion (Escher's Tunnel Mix).milk" \
  --audio "$audio" --fps 60 --frames 121,301 \
  --output reports/fidelity/aipc-repeat/classic
```

Any accessible `.milk` file can be selected. A fresh process runs the one
preset from startup through each requested frame, with preset switching and
manual feedback controls disabled. `--frames` uses one-based submitted frame
numbers from 1 through 10000. The simulation starts at zero and advances by
`1 / fps` per frame, so frames 121 and 301 are 2 and 5 simulated seconds at
60 FPS. `--mesh` defaults to `64x48`. Frame and FPS changes affect feedback
history, even when the requested timestamps coincide.

Omit `--audio` for silence, or supply a stereo PCM16 WAV at 8–192 kHz. Replay
feeds the usual MilkDropVK analyzer with the file's samples at virtual 60 Hz
analysis ticks, up to the current simulation time. It starts with an empty
audio history and supplies zeros after the file ends. PipeWire routing and
wall-clock playback latency are outside this mode. The underlying application
options are `--audit-frames N` and `--audit-audio WAV` with `--preset` and `--fps`.

For the AIPC cases, keep the audio, FPS, and frame numbers the same and choose these presets.

| Case | Preset in `Milkdrop-Original` | Inspect |
| --- | --- | --- |
| Classic | `Aderrasi - Contortion (Escher's Tunnel Mix).milk` | Tunnel opening, waveform position, and feedback direction |
| Programmable warp | `Stahlregen & flexi + Geiss + Rovastar + Shifter - Fractal Feedback (for Hexcollie).milk` | Repeated fractal feedback and the placement of the newly drawn shapes |
| Programmable composite | `Eo.S. + Geiss - glowsticks v2 03 music shifter edit b (water mix).milk` | Animated noise displacement, blur and color mapping |
| Both shaders | `fed - slowfast 1.1.milk` | Feedback motion and composite transfer curve |

For a loader-order check on AIPC, run `MESA_VK_DEVICE_SELECT=10005:0000
vulkaninfo --summary` and set the same variable for the capture command.
This moves llvmpipe to the first enumerated position while allowing Venus to
remain visible. The frame logs must still name `Virtio-GPU Venus` and `venus`.

### projectM comparisons

An existing projectMSDL capture can accompany the Venus run. Pass
`--projectm-archive PATH/TO/reference` to copy its images and provenance into
the case directory after checking the preset hash, WAV hash and frame hashes.
The reference manifest must confirm preset selection and the playback monitor.
The verified Contortion run on AIPC is under `reports/fidelity/run12-texwrap/`.
For fresh projectM captures, use `capture --renderer reference` below from an
X11/XWayland session with projectMSDL. Supply the same preset and WAV, and
verify the selected preset and audio source in the reference log and manifest.

Compare recognizable structure, motion, audio response, and the effect of
each authored shader. The projectM images are observations taken near the
requested playback times. Each renderer has its own initialization, RNG,
audio analysis, render cadence, shader implementation and feedback history.
MilkDropVK's current preset and frame RNG are repeatable for a fresh run;
randomly selected external textures can still vary. Use the same texture assets
(`--texture-path`) and repeat the same capture before attributing a difference
to a preset semantic. Keep the original reference frames and their timestamps.

## Observational X11/XWayland capture suite (phase 1)

The suite creates **reference and candidate image sequences for the SAME `.milk` file**,
controlled window size, mesh, nominal frame rate, and *file-based test signal*.
It captures just the application client area (not window frames, terminal or desktop),
rejects dimension mismatches, and saves hashes and command lines for repeatability.
When projectMSDL ignores `window.width`/`window.height` on GNOME/XWayland,
the harness now requests **actual X11 client resizing** before playback, waits
for a stable 1600×900 window, and rechecks dimensions during the capture. It
never stretches, crops or interpolates reference images to hide a mismatch.
It is a practical way to locate **large visual errors** such as a circular waveform
rendered as a horizontal line, misplaced feedback, excessive brightness or a missing shape.

**Limit:** projectMSDL and MilkDropVK are independent processes with independent
RNG state, simulation clocks, graphics frame history, and audio capture latency.
Playing the same file through PipeWire makes input more consistent but is **not**
sample-exact audio injection, fixed-timestep rendering, or an aligned framebuffer
history. The pixel-difference numbers quantify observed differences; they are **not**
calibrated "visual fidelity percentages". Use the optional repeat-reference run to
measure natural variability in the reference renderer. A later phase should add
native deterministic frame/audio injection to both engines.

## Requirements (Manjaro Linux / GNOME Wayland)

```bash
sudo pacman -S --needed xdotool xorg-xwd imagemagick python-pillow
command -v pw-play
command -v projectMSDL
command -v magick
```

`pw-play` normally comes with PipeWire tools. Both renderers are launched with
`SDL_VIDEODRIVER=x11`, allowing window-ID capture under GNOME using **XWayland**
without relying on Wayland compositor screenshot permissions. `DISPLAY` must be
present. A native-Wayland-only application is not supported by this backend.
If `projectMSDL` is installed under a different name/path, pass `--projectm-bin`.

**Audio routing prerequisite:** In projectMSDL, use its audio-input selector
(Ctrl+I on versions that support it) to select the **monitor of the sink** used
by `pw-play`, not an unrelated microphone. MilkDropVK should already be monitoring
that sink through PipeWire. You can use `wpctl status` to inspect devices.
Confirm both visualizers actually respond to the test signal before trusting the
comparison. This suite cannot automatically prove that projectMSDL selected the
correct input. Run with desktop audio notifications disabled and avoid playing
any other audio during captures; both applications would see that too.

`projectMSDL` is an **additional compatible reference** for classic presets, not a
pixel-identical oracle for MilkDrop3 on Windows. Check textures are available for
presets that use custom images; pass `--texture-path /path/to/texture-pack` as needed.

## First run: four selected presets

Run in your MilkDropVK source directory, after applying this patch:

```bash
cd ~/Downloads/milkdrop/milkdropvk-starter

# 1. Make a reproducible 24-second stereo test signal.
python3 scripts/fidelity_capture.py audio \
  --output reports/fidelity/reference-audio.wav --duration 24

# 2. Verify the four presets it plans to run, without launching either GUI.
python3 scripts/fidelity_capture.py suite \
  --cases reports/visual-test-cases.json --dry-run

# 3. Capture both renderers at audio +2, +5, +10 and +15 seconds.
python3 scripts/fidelity_capture.py suite \
  --cases reports/visual-test-cases.json \
  --audio reports/fidelity/reference-audio.wav \
  --output reports/fidelity/run01 \
  --groups baseline,builtin_wave_modes --max-cases 4 \
  --times 2,5,10,15 --fps 60 --mesh 64x48 \
  --repeat-reference
```

When finished, open `reports/fidelity/run01/index.html` in a browser.
For each preset, the suite creates the following files:

```text
run01/
  plan.json
  suite-result.json
  index.html
  <preset-slug>/
    reference/               # projectMSDL
      renderer.log
      manifest.json          # preset/audio SHA256, config, capture times
      frame_002.000.png
      frame_005.000.png
      frame_010.000.png
      frame_015.000.png
    candidate/               # MilkDropVK
      renderer.log
      manifest.json
      frame_002.000.png
      ...
    comparison/
      index.html
      compare_002.000.png    # reference | MilkDropVK | amplified difference
      compare_002.000.json
      report.json
      metrics.csv
    reference-repeat/        # only with --repeat-reference
    reference-stability/     # estimate reference-vs-reference variation
```

Each numerical report includes **RGB mean absolute error (MAE), RMSE, PSNR,
brightness, dark pixel fraction, a coarse edge estimate, center/outer brightness
ratio, and radial luminance profile**. These last geometry descriptors are useful
for detecting the central dark hole of a tunnel versus a bright filled oval.
They do not depend on screenshots having the same filename or browser zoom.

The `.milk` preset is not edited. For projectMSDL, an isolated temporary directory
contains a **single symlinked `.milk` file** to force the same preset, and a
private `XDG_CONFIG_HOME/projectM/projectMSDL.properties` pins its render
configuration and prevents altering your daily projectMSDL settings. MilkDropVK
runs with its existing `--preset`, `--mesh` and `--fps` flags. Each application
starts fresh, captures the prescribed sequence, and exits before the next starts.

## Other cases and comparison commands

Capture only one preset at a time:

```bash
P="$HOME/presets-milkdrop-original/Milkdrop-Original/Aderrasi - Contortion (Escher's Tunnel Mix).milk"

python3 scripts/fidelity_capture.py capture \
  --renderer reference --preset "$P" \
  --audio reports/fidelity/reference-audio.wav \
  --output reports/fidelity/single/reference --times 2,5,10

python3 scripts/fidelity_capture.py capture \
  --renderer candidate --preset "$P" \
  --audio reports/fidelity/reference-audio.wav \
  --output reports/fidelity/single/candidate --times 2,5,10

python3 scripts/fidelity_compare.py \
  --reference reports/fidelity/single/reference \
  --candidate reports/fidelity/single/candidate \
  --output reports/fidelity/single/comparison
```

Capture all 14 selected cases: `--groups '' --max-cases 0` (remove the default
four-case limit). If projectMSDL starts with a UI overlay, hide it using its UI
shortcut before the scheduled screenshots (or adjust `--warmup 5`); do not include
UI chrome in comparisons. Keep the windows unobscured and do not move/resize them.

## Known failure modes

- **"no visible X11 window for PID"**: check `echo "$DISPLAY"`, try
  `SDL_VIDEODRIVER=x11 projectMSDL` manually, and inspect the renderer log.
  Your projectMSDL build may fork a launcher or be running under native Wayland.
- **projectMSDL starts at 512×512 or as a 6144×3318 fullscreen window**:
  Some builds or GNOME/XWayland setups disregard the private configuration's
  initial dimensions. The harness now attempts to remove fullscreen/maximized
  EWMH window state and requests `xdotool windowsize WINDOW_ID 1600 900` before
  audio starts. It verifies exact and stable client dimensions; it does **not**
  post-process screenshots to force them to match.
- **Resizing is refused**: inspect `<case>/reference/manifest.json` for
  `initial_window_pixels` and `window_resize.commands`; inspect `renderer.log`
  for projectMSDL settings errors. To reproduce manually while projectMSDL runs:
  `xdotool search --onlyvisible --name projectM`, then
  `xdotool windowstate --remove FULLSCREEN WINDOW_ID` and
  `xdotool windowsize WINDOW_ID 1600 900`. If XWayland refuses EWMH requests,
  try an actual GNOME X11 session for this capture suite. Avoid altering
  desktop scaling or resampling images merely to make metrics comparable.
- **MilkDropVK size differs**: the current MilkDropVK implementation creates a
  1600×900 window, so a different `--width`/`--height` requires a corresponding
  MilkDropVK window-size option; the suite deliberately does not resize the
  candidate until that is implemented.
- **Reference doesn't show the selected preset**: confirm the title/log. The
  installed projectMSDL version must support `--presetPath` and load the only
  preset in the isolated directory. This isn't silently treated as a success.
- **Audio appears unresponsive**: route the correct PipeWire monitor source
  to projectMSDL; rerun. Pixel metrics from the wrong audio input are invalid.
- **XWD returns a blank image**: XWayland/compositor capture restrictions may
  apply; use an X11 desktop session for this phase or capture manually using
  the existing `compare_preset_frames.py` tool.
- **PNG dimensions mismatch**: the pipeline stops rather than interpolating
  image pixels, to prevent false improvement of a score.

## Run the harness unit tests

```bash
python3 tests/fidelity_capture_test.py
ctest --test-dir build --output-on-failure
```

The Python tests run without launching either renderer, the display server or
PipeWire. Full screenshot capture must be validated on the Manjaro workstation.

## Future deterministic capture milestone

For rigorous per-pixel time-aligned comparisons, both engines must accept
*identical timestamped PCM blocks*, a fixed simulation delta and frame index,
controlled RNG seeds, identical mesh/resolution, clean preset state and image
assets, and save framebuffers internally without passing through a compositor.
This phase intentionally does not claim those controls are already implemented.
