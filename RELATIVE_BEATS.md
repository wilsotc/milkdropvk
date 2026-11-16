# Relative beat variables and live spectrum visibility

EEL `bass`, `mid`, `treb`, and their `_att` variants should represent the
current audio loudness relative to a recent baseline, with steady input near
1, rather than the absolute FFT energy (which is often much smaller). The
analyzer now fills optional `SoundInfo::beatImmediate` and `beatAttenuated`
arrays; these feed presets when `hasRelativeBeat` is true. Synthetic/legacy
`SoundInfo` values without this flag use the original absolute arrays so the
existing 101 feature fixtures keep their previous meaning. Builtin waveform
mode 3 uses the same relative treble when available, and the raw absolute
arrays remain unchanged for debug visualizations.

The detector's baseline is a 4-second low-pass, `_att` an asymmetric
attack/release filter (80/280 ms), with elapsed time derived from newly
published PCM samples rather than rendering FPS. Startup initializes on first
nonzero energy instead of dividing by zero. Values are finite and capped
at 30. This is **relative-level semantics**, NOT exact MilkDrop 2 beat
frequency bands or exact Winamp initialization and smoothing coefficients.
Future fidelity work should directly compare the original beat detector.

`tests/fixtures/milkdrop/custom_wave_audio/spectrum_full.milk` is a numerical
probe with only four red point samples, so it looks almost black even when
the FFT works. To view live spectrum, instead run:

    ./build/milkdropvk --preset tests/fixtures/milkdrop/custom_wave_audio/spectrum_live_visual.milk --fps 120

The new fixture uses 128 connected green samples with a quiet baseline at
`y=0.75` and compresses the dynamic spectrum height into the viewport with
`value1/(1+abs(value1))`. It is a **manual visualization** rather than one
of the 101 synthetic numeric fixtures. Testing with actual audio (including
silence and a full-band signal) is still required for real GPU verification.
