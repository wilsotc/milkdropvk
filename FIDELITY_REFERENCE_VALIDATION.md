# MilkDropVK reference capture verification (projectMSDL 3.x)

The `run03` captures supplied on 2026-11-15 were **not valid** visual fidelity references:
projectMSDL displayed the projectM logo preset rather than the requested `.milk`
preset, read `/home/chris/.projectM/config.inp` instead of the isolated
`projectMSDL.properties`, and recorded `HD Pro Webcam C920 Analog Stereo` rather
than the audio playback monitor. The old MAE values must not be used for fidelity
tracking.

The updated harness defaults to `--projectm-backend legacy`, appropriate for the
older Manjaro `projectm-sdl` / projectM 3.1.x application. It now:

1. Places `config.inp` under a private HOME in each capture's output directory.
2. Sets the legacy `Preset Path` to a directory containing only the selected
   preset and disables shuffle, hard cuts, and short preset duration.
3. **Requires confirmation in projectMSDL's own output or window title** that
   the correct `.milk` file is selected. Attempts `N` once for legacy startup.
4. Requests the default PipeWire/PulseAudio sink monitor, then **verifies the
   actual opened capture device** contains the word `monitor`. It cycles inputs
   using `Ctrl+I` when required, failing if none can be verified.
5. Stops the suite without producing an image comparison when these checks fail.

To run the first case after applying the patch:

```bash
cd ~/Downloads/milkdrop/milkdropvk-starter
python3 -m unittest discover -s tests -p 'fidelity_capture_test.py' -v
python3 scripts/fidelity_capture.py suite \
  --cases reports/visual-test-cases.json \
  --audio reports/fidelity/reference-audio.wav \
  --output reports/fidelity/run04-validated \
  --groups baseline --max-cases 1 --times 2,5,10 \
  --fps 60 --mesh 64x48 --repeat-reference \
  --projectm-backend legacy
```

For the newer projectMSDL 4 frontend, select `--projectm-backend modern`.

If the reference fails audio validation, check what PipeWire exposes:

```bash
pactl get-default-sink
pactl list short sources
```

The source `YOUR_DEFAULT_SINK.monitor` must be available to projectMSDL's
capture backend. Merely setting `PULSE_SOURCE` cannot guarantee the old SDL
application selects it; the **opened** device must be confirmed in the log.
Never substitute a microphone capture and call the numerical results fidelity.

The logs and manifests stay in each case's `reference/` directory on failure.
Reference images still have wall-clock, audio latency and RNG variability;
these checks remove two major false comparisons but do not make the two
renderers bitwise deterministic.

## Follow-up: legacy 3.1.x does not always announce presets in renderer.log

The November 15 `run04-validated` log proved that projectMSDL read the private
`config.inp` but contained **no** preset-selection message. It opened the C920
webcam as capture device index 0. A log-only preset verifier cannot work
reliably with that version.

The next correction:

- Stages an actual regular `.milk` file, **not a symlink** (preset scanners may
  ignore symlinks), and checks its SHA256 against the original.
- Watches that file via Linux `inotify` while projectMSDL runs. Sends `N` to
  advance past projectM's built-in logo. If needed, activates the X11 window
  and tries `N` again with XTest input. Verifies the requested file is opened
  **after the explicit next-preset command**. An open proves the renderer
  accessed the file; it does *not* prove the visual output is accurate. A
  screenshot should still be checked manually on the first successful run.
- Finds the PulseAudio/PipeWire-Pulse **source-output owned by projectMSDL's
  process PID** and moves that one recording stream to the default playback
  sink monitor (`pactl move-source-output`). Verifies the `source` index after
  the move. This is more reliable than SDL's startup device label, which can
  continue to say 'webcam' after the audio server reroutes the stream. The
  capture fails closed if the stream cannot be verified. It never reroutes an
  unrelated application's microphone.

Use a new output directory:

```bash
python3 scripts/fidelity_capture.py suite \
  --cases reports/visual-test-cases.json \
  --audio reports/fidelity/reference-audio.wav \
  --output reports/fidelity/run05 \
  --groups baseline --max-cases 1 --times 2,5,10 \
  --fps 60 --mesh 64x48 --repeat-reference --projectm-backend legacy
```

Successful setup should show both:

```text
[reference] observed projectMSDL open preset: Aderrasi - Contortion (Escher's Tunnel Mix).milk
[reference] confirmed Pulse capture route: alsa_output...monitor
```

If the second step fails, inspect the live recording streams with:

```bash
pactl -f json list source-outputs | python3 -m json.tool
pactl list short sources
```

Do not compare old `run03`/`run04` results against new validated results.
Note that the source still has independent timing, random-seed and feedback
history, so image comparisons remain useful diagnostics rather than fully
synchronized, deterministic numerical fidelity scores.


## GNOME Wayland: manual preset navigation (2026-11-15)

On GNOME Wayland, the automated legacy `xdotool` preset switching can fail:
`xdotool key --window` emits XSendEvent, which SDL may ignore, and the
XTest-based fallback cannot reliably focus/input to a Wayland-managed window.
A GNOME Remote Desktop consent dialog may also appear during capture, though
its initiating process has not been identified. Do **not** grant desktop-control
access merely to run this test; cancel the dialog.

Use this **diagnostic mode** for a single preset:

```bash
python3 scripts/fidelity_capture.py suite \
  --cases reports/visual-test-cases.json \
  --audio reports/fidelity/reference-audio.wav \
  --output reports/fidelity/run06-manual \
  --groups baseline --max-cases 1 --times 2,5,10 \
  --fps 60 --mesh 64x48 --projectm-backend legacy \
  --reference-navigation manual
```

When prompted, focus the projectM window and press **F3** to display its
current preset name. If the exact expected preset is already running, do **not**
press `N`: a one-preset playlist may not reopen the file when advanced. If a
logo or different preset appears, press the physical **N** key, then check the
F3 label again. Hide the preset-name overlay before capturing, return to the
terminal, and type uppercase `YES` only if the name matches exactly.

The inotify watcher begins **before** projectMSDL launches. The harness now
retains preset-open events from startup as well as navigation; previous
versions mistakenly discarded startup events and could reject an already
loaded singleton preset. A read and immediate close still produces an
`IN_OPEN` event. The file-open check alone does not prove visual correctness;
the independent human F3 verification is also required. The harness does not
inject `N` or `Ctrl+I`; audio routing still uses `pactl` and must succeed.

If **neither** startup nor navigation generates an event, or F3 cannot show the
correct preset, do not confirm. Inspect the isolated `config.inp`, check its
`Preset Path`, and verify projectM's preset browser actually lists the file.
Do not treat failed output as a reference image. Human confirmation and a
file-open event are *not* pixel-accurate fidelity certification.

`--repeat-reference` will ask for a physical `N` each time the reference is
started, so omit it for the first successful diagnostic run.
