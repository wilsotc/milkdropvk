# Classic MilkDrop EEL parser recovery — corpus-driven changes

This patch addresses errors observed in the original MilkDrop `.milk` preset
collection using the `preset_audit` utility. It is about **parse acceptance**,
not visual equivalence with MilkDrop or projectM.

## Parser updates

- Numbered `per_frame_init_N`, `per_frame_N`, `per_pixel_N` and `per_vertex_N`
  entries are pieces of an EEL program, not necessarily independent statements.
  Join the fragments **without inventing semicolons**, including when a
  variable name, function call or arithmetic expression straddles entries.
- Preserve the end of `//` comments so subsequent numbered fields are not
  consumed as part of the comment.
- For backward compatibility, if joined EEL does not compile, retry the old
  one-statement-per-field interpretation. Successful fallback is reported in
  the preset warnings so the audit can identify it.
- Add EEL's integer bitwise `&`, `|` and `~` (XOR), plus their compound
  assignment forms. These are **not** boolean operators; `&&` and `||` remain
  logical operators. EEL's bitwise operator group has equal precedence.
  These operations use defined, clamped signed 32-bit integer conversion in
  CPU and generated GLSL to avoid undefined conversion behavior. Extreme
  integer values may differ from other EEL runtimes using 64-bit integers.
- Allow expression-only statements where EEL discards the result. This does
  not repair author typos or assign the result to a guessed variable.
- Mirror bitwise operations in the generated Vulkan per-pixel source.

## Real failing-preset fixture validation

The user-supplied archive contained 85 original presets that failed the
previous parser. On that *subset*, the updated parser accepted **84 / 85**;
only one still failed because its static setting is literally `rot=-` and is
not a valid number. The accepted presets still have other unsupported MilkDrop
features. **Do not extrapolate the 84/85 result to overall visual fidelity.**

The updated parser was tested against all 85 provided `.milk` files without
copying those copyrighted files into this patch. The patch contains only a
minimal, original synthetic regression fixture.

## Re-run the full original collection

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure

mkdir -p reports
./build/preset_audit \
  --json reports/milkdrop-original-parser-v2.json \
  --csv reports/milkdrop-original-parser-v2.csv \
  ~/presets-milkdrop-original/Milkdrop-Original
```

Important: `parsed_subset` means the EEL parser accepted the recognized parts,
not that custom waves, shapes, shaders and rendering match the reference.
The previous 552-file audit accepted 467; after patching, validate the *entire*
collection on the workstation to detect any changes outside the 85-file subset.
