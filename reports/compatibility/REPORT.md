# Original MilkDrop compatibility on AIPC

The input collection is `/home/chris/presets-milkdrop-original/Milkdrop-Original`, from `e03b83e3338d8f1ed6cbcf908c719f249ef24288`. All 552 input files were inventoried. The [original pack](https://github.com/projectM-visualizer/presets-milkdrop-original) distributes the [companion textures](https://github.com/projectM-visualizer/presets-milkdrop-texture-pack) separately.

The collection audit used one process per preset for the parser and renderer, compiler and renderer timeouts, a private GNOME Wayland compositor, 1600×900 Vulkan framebuffer readback, the VirtIO ICD alone, and Khronos validation 1.4.341. The standard window is eight frames at 60 virtual FPS with the generated 48 kHz stereo WAV. The last image represents about 0.117 simulated seconds. Each case records the input SHA-256, exit code, frame completion, actual authored stage selection, validation errors, and framebuffer checksum. The original `before` binaries retain the starting renderer and parser. The full `after` pass measures the blur-range fix at identical settings. The final build also corrects signed EEL power and has dedicated math and asset-enabled passes, recorded separately.

## Evidence

This repository retains the written findings and reproduction procedure. The downloadable JSON, CSV, logs and framebuffer captures below are local audit outputs. Regenerate them with the commands in the [audit procedure](../../RUNTIME_PRESET_AUDIT.md).

- Full static [inventory JSON](inventory.json), [inventory CSV](inventory.csv), and [SPIR-V report](spirv.json).
- Full original runtime [JSON](before/audit.json) and [CSV](before/audit.csv), and full post-blur-fix [JSON](after/audit.json) and [CSV](after/audit.csv). Each case points to its renderer log.
- Final-build [per-vertex power subset](after-power/audit.json), [asset-enabled subset](assets/audit.json), [reproduction fixtures](reproductions/audit.json), and [representative readbacks and HDR results](probes/summary.json).
- Dark-frame follow-up [standard WAV](late-black/audit.json), [remaining standard-WAV cases](late-black-additional/audit.json), [controlled treble-onset WAV](probes/treble-step.wav), and its [first](treble-black/audit.json) and [second](treble-black-additional/audit.json) runtime reports.
- [Final CTest log](ctest-final.log), [original crash stack](cope-before.log), and [three-level GPU blur reference check](probes/blur-kernel-check.log).

## Full-collection results

| Measurement | Starting build | Blur fix |
| --- | ---: | ---: |
| Files exercised | 552 | 552 |
| Parsed | 549 | 550 |
| Runtime successful and captured | 549 (99.46%) | 550 (99.64%) |
| Runtime crash | 1 | 0 |
| Expected malformed input or profile rejection | 2 | 2 |
| Timeout or other render failure | 0 | 0 |
| Authored fragment variants compiled | 720 | 723 |
| Shader presets with all authored stages active, without companion textures | 226 | 227 |
| Cases with Khronos validation errors | 0 | 0 |

`cope - digital sea.milk` is the sole runtime-status change in the full comparison. All 549 presets that captured successfully in both passes produced the same framebuffer checksum at the sampled frame. Both parsers also used the same preset file bytes and both renderers consumed the same WAV.

The corrected inventory found 543 presets with per-frame equations, 383 with per-vertex equations, 530 with audio-expression tokens, and 552 with feedback parameters. It records 426 custom-wave definitions and 426 custom-shape definitions at the preset level. Statically enabled slots occur in 180 and 262 presets respectively. There are 238 authored warp stages, 247 authored composites, and 249 presets with either. Shader code uses blur tokens in 202 presets. The full run logged actual compute-blur activation in 198 presets. The classifications and authored-token flags are recorded per input in the audit JSON and CSV.

The final signed-power build rendered all 68 per-vertex power candidates. Nine captured frame hashes changed at the same input and frame compared with the blur-only build. The 68 are a source-based retest scope. The trail fixture provides the direct semantics check.

The no-asset pass recorded 22 presets falling back from an authored shader stage due to texture availability. All 70 texture-request candidates rendered every authored stage with the companion pack at `6368812f27bc747b517218fbf89d21d59afce4d9` and an SDL2_image 2.8.8 build. The union of independent passes exercised every authored stage for all 249 shader presets. [Cross-profile coverage JSON](coverage.json) · [CSV](coverage.csv) · [Affected preset names](affected-presets.md)

Final-build captures at the two-second mark reproduced the earlier Contortion, Fractal Feedback, Glowsticks and slowfast 1.1 images. The three-level compute comparison stayed within one 8-bit value of the CPU blur reference. HDR10 BT.2020 PQ completed eight frames with validation enabled and zero errors. All 52 CTest cases passed after each numerical fix. [After blur fix](ctest-after-blur.log) · [Final suite](ctest-final.log)

### Dark-frame triage

The short pass flagged 28 all-black readbacks. All 28 were rerun through frame 121 at 2 simulated seconds. Ten developed visible content with the original WAV. Of the 18 that were still black, 14 developed visible content when replayed with the same-timed WAV containing a controlled 4.2 kHz treble onset. In `Geiss - Reaction Diffusion 2.milk`, the authored warp gates injection of noise into feedback on `saturate(treb_att-1)`. That case changed from black to about 1.41 million nonblack pixels in the 1.44 million pixel framebuffer with the treble input. These results make timing and audio excitation part of reproducing a dark image.

Four cases still showed black at the sampled time with both signals. Their runtime and authored shader checks passed. They remain visually suspect for deeper analysis. [Affected preset names](affected-presets.md)

## Confirmed defects and reproductions

### Nested blur clamp bounds

`cope - digital sea.milk` aborted during initial feedback-state creation in the parser and during renderer startup. The preset sets the first range to `[0.4, 1]` and its children to `[0, 1]`. Subtracting a float-rounded parent width from `1.0f` rounded the upper clamp bound below `0.4f`. A child that fills its parent now inherits the parent's endpoints exactly. Narrower child ranges use double-precision placement inside the existing parent, then round back to float for Vulkan. Re-sanitizing a computed child as a new independent interval could move its bounds outside its parent, so each level now consumes the already valid parent interval.

```sh
fixture=tests/fixtures/milkdrop/pixel_shaders/blur_full_parent_bounds.milk
build-aipc/audit-baseline/preset_audit "$fixture"
build-aipc/preset_audit "$fixture"
```

The before command aborts with `std::clamp`'s `!(__hi < __lo)` assertion. The second parses successfully. The expanded `pixel_shader_blur_math` test checks exact endpoint inheritance and nested containment.

### Signed power in per-vertex EEL

Passing a negative base through GLSL `pow` gave undefined results for a runtime integer exponent. The CPU evaluator uses signed `std::pow` semantics. A diagnostic EEL expression animated geometry through a uniform exponent. On Venus its expected white feedback trail at `(560, 450)` was missing in the GPU mesh and present in the CPU mesh before the fix. Both meshes now draw it. The lowering handles `pow()` and `^`, including odd/even integer exponents, zero and non-finite inputs. Invalid fractional powers reach the existing assignment sanitization. This change is scoped to the EEL vertex generator. [GLSL specification](https://registry.khronos.org/OpenGL/specs/gl/GLSLangSpec.4.60.html) · [Before and after readbacks](probes/signed-power.png)

```bash
for mesh in gpu cpu; do
  extra=()
  if [ "$mesh" = cpu ]; then extra+=(--force-cpu-mesh); fi
  python3 scripts/collection_compatibility.py tests/fixtures/milkdrop/pixel_shaders \
    --build build-aipc --match '^warp_signed_power' --frames 3 --keep-frames '.*' \
    --audio reports/fidelity/reference-audio.wav --validation \
    --output "reports/compatibility/repro-power-$mesh" "${extra[@]}"
done
```

Repeat with `--renderer build-aipc-compat-probes/milkdropvk-before-signed-power` for the renderer with only the blur fix. In the new CTest coverage, `gpu_warp_source` checks both operators, negative fractional power, `0^0`, zero to a negative exponent, and an uninitialized variable divided by zero.

## Classifications and expected limits

- `Idiot24-7 - Ascending to heaven 2.milk` contains `rot=-`. The parser rejects the incomplete numeric field. Run `build-aipc/preset_audit --fail-on-parse tests/fixtures/milkdrop/equations/invalid_static_rot.milk` to reproduce.
- `Rovastar - Torrid Tales.milk` requests built-in waveform mode 8, outside the 2.25c profile's implemented range. Run `build-aipc/preset_audit --fail-on-parse tests/fixtures/milkdrop/builtin_wave_modes/outside_original_wave_mode.milk` to reproduce.
- `Phat_Zylot_Eo.S. work with lines.milk` requests unsupported red-blue stereo presentation and renders its regular image. A `[preset00]` file with `bRedBlueStereo=1` on the following line reproduces the warning.
- `Unchained - Free to Feel (Valium Remix).milk`, `Zylot - Building Block of color - Bitcore Tweak.milk`, and `fiShbRaiN - when robots take over the world.milk` use side-effecting per-vertex EEL and retain the supported CPU evaluator on a Venus-rendered frame. A `[preset00]` file with `per_pixel_1=dx=rand(0.1);` on the following line reproduces CPU mesh selection.
- A missing external image can leave a preset running with classic fallback for one stage. The minimal `missing_external_sampler.milk` fixture compiles and presents while logging its intentionally unavailable sampler. The original texture-dependent presets can be rerun with `--texture-dir` and an `SDL2_image` build.
- Glowsticks (water mix) has the previously reported minor visual discrepancy. Both shader activation and its blur-pyramid use were verified. Its two-second frame matched the previously captured MilkDropVK frame. The discrepancy remains a subjective follow-up.
- Frame completion, stage selection, and shader compilation are separate measurements. Audio phase, RNG state, file texture selection, and feedback history affect appearance. Black startup frames are flagged for a later-window follow-up. The source inventory's arithmetic flags detect authored tokens, so they describe candidates for numerical checks.

## Next milestone

Establish an asset-complete semantic capture suite at multiple points in a fixed audio timeline. Prioritize presets that remain dark after warmup and controlled probes for EEL register lifetime, CPU/GPU numerical agreement, long feedback accumulation, and Glowsticks' noise/blur/composite behavior. Use per-feature assertions and confirmed authored shader paths for pass criteria.

See [the audit procedure](../../RUNTIME_PRESET_AUDIT.md) for commands, the Wayland requirements and targeted retries.
