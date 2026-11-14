# First-stage `.milk` preset support (experimental)

This stage is **not** a full MilkDrop EEL / NSEEL interpreter, a projectM
replacement, or a MilkDrop3-compatible preset renderer. It preserves the
working SDL/Vulkan + PipeWire + feedback path and adds a small, compiled
EEL-like interpreter for **uniform per-frame feedback parameters**.

## Try it

```sh
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
./build/milkdropvk --preset presets/starter-feedback.milk
```

Alternatively, drop a `.milk` file onto the SDL window; press **R** to
reload the active file. The existing `1/2/3`, `Q/E`, `A/D`, `Z/X`, `F11`,
and Escape controls still work. Manual warp adjustments are offsets from
preset values. An invalid preset logs a reason and leaves the previous
preset (or the original demo if none) active. The first preset is not loaded
by default, preserving existing behavior.

## Implemented

- `[preset00]` parsing; static numeric `zoom`, `rot`, `decay` (`fDecay`),
  `dx`, `dy`, `cx`, `cy`, `sx`, `sy`, `warp` (`fWarpAmount`),
  `wave_r/g/b/a` and selected `fWave*` aliases.
- `per_frame_init_N` executes once on load; `per_frame_N` evaluates every
  frame, in numeric order. Render parameters reset to their static/init
  defaults every frame, while user variables such as `q1..q32` persist.
- EEL-like subset: arithmetic `+ - * / %`, comparisons, `&&`, `||`,
  `!`, assignments including `+=`, `-=`, `*=`, `/=`, and functions
  `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `abs`, `sqrt`,
  `sqr`, `exp`, `log`, `log10`, `floor`, `ceil`, `int`, `sign`,
  `pow`, `min`, `max`, `clamp`, `if`, `above`, `below`, `equal`,
  `band`, `bor`, `bnot`.
- Read-only frame inputs supplied as EEL variables: `time`, `frame`, `fps`,
  `bass/mid/treb`, `bass_att/mid_att/treb_att`; user variables and wave
  colors are supported. These are approximations; MilkDrop's normalization
  and variable lifecycle are not reproduced exactly.
- Direct mapping of uniform zoom/rotation/decay/translation/center/stretch
  to the feedback shader. `warp` remains an **approximate radial ripple**.
  With `per_pixel_N`, the CPU warp mesh adds spatial deviations.

## Not yet implemented

- The full NSEEL language, EEL memory/register features, semantically exact
  functions, preset-defined custom shapes/waves, per-vertex code,
  shader-body HLSL (`warp_*`, `comp_*`), `.milk2` double presets, transitions,
  preset menus and automatic playlist changes.
- Unsupported functions/operators in `per_frame` or `per_frame_init` fail
  the load **with an error**, including for invalid `per_pixel_N`.
  Unsupported per-vertex / custom shape / HLSL fields and unrelated
  static metadata are **skipped with explicit warnings**
  in the terminal, instead of claiming full compatibility.
- `per_pixel_N` now runs on a configurable CPU warp grid. See `WARP_MESH.md`.
  Its UV-offset interpolation is an approximation, not MilkDrop's exact mesh.
- Unknown *variable names* evaluate to zero until assigned (matching a
  useful subset of EEL behavior). Do not use this version for untrusted
  large preset collections without additional resource limits and review.

The original user-visible demo remains the default when no preset is loaded.
