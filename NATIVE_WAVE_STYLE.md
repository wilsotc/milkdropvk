# Native wave color and volume opacity (MilkDrop 2.25c)

The common original `.milk` header includes `bMaximizeWaveColor`,
`bModWaveAlphaByVolume`, `fModWaveAlphaStart`, `fModWaveAlphaEnd`, `fRating`
and `bRedBlueStereo`. The first four alter native-wave rendering; `fRating`
is playlist metadata. `bRedBlueStereo=0` is a supported no-op; nonzero
red/blue stereo remains explicitly diagnosed as unsupported.

`bMaximizeWaveColor=1` normalizes the waveform RGB components so the
largest reaches 1, provided it exceeds 0.01. In contrast to custom waves,
this is an original native-wave effect; per-frame EEL can change
`wave_brighten` without changing the static waveform RGB values.

When volume modulation is enabled, native-wave alpha is multiplied by
`clamp((volume - start)/(end - start), 0, 1)`, where volume is the mean of
relative bass, mid and treble levels, the same relative analysis feeding
EEL `bass`, `mid` and `treb`. The 2.25c source uses a 0.333 factor, reproduced
here. Equal endpoints are treated as a step rather than dividing by zero.
After modulation, alpha is clamped to [0,1].

The mode-1 spiral's 1.25x alpha boost is applied before modulation.
Mode-2/5 fade coefficients and mode-3's treble-squared replacement already
reside in the waveform geometry generator and are retained. Custom wave slots
are unaffected by native-wave styling.

This change does not implement stereo anaglyph rendering or preset blends,
and does not claim matched audio-level calibration against the Windows
reference. Test `waveform_geometry` for numerical color/alpha invariants,
`preset_script` for static parsing, EEL override and reload isolation.
