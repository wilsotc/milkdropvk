# Audit-driven shader compatibility

The original collection includes presets using `GetPixel`, `GetMain`, local
`const` declarations and writable `rad`/`ang`. Both sampling helpers return
RGB from the stage's main canvas, equivalent to `tex2D(sampler_main,p).xyz`.
Lowercase `tex2d` and `tex3d` use the same sampler dimension validation and
native images as their uppercase spellings. Local `const` requires an
initializer and cannot be reassigned, including by component writes and loop
increments. Scope is restored at branch/loop boundaries. Global constants and
arrays are still outside the supported subset. Polar coordinate writes affect
only this invocation; no EEL state is changed. Other previously read-only
inputs remain read-only.

`preset_audit` JSON schema 3 adds `warp_translated`, `composite_translated`
and `all_authored_shaders_translated` summary counts, and flags for each stage
in per-preset JSON and CSV. The terminal lists the 20 most frequent exact
stage rejection messages. The existing conservative `parsed_subset` status
is unchanged; it is not a count of shader failures. Successful translation
is not SPIR-V compilation, successful texture resolution, or visual fidelity.

Run `ctest --test-dir build --output-on-failure`, then:

```sh
env -u MILKDROPVK_HDR ./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_legacy_aliases.milk --fps 120
./build/preset_audit --json ~/Downloads/milkdrop-geiss-audit.json --csv ~/Downloads/milkdrop-geiss-audit.csv "$HOME/presets-milkdrop-original/Milkdrop-Original"
```

The fixture writes a constant canvas in warp and checks the two aliases,
lowercase texture lookup, const declarations and polar assignments in comp.
Green means the numerical checks passed; confirm both programmable stages
are active. The audit provides CPU translation counts, not a GPU certification.
