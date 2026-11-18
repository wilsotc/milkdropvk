# Geiss MilkDrop 2: external 2D textures

Reference: https://www.geisswerks.com/milkdrop/milkdrop_preset_authoring.html
(section 3f, disk textures and random texture selection).

The translator now accepts `sampler sampler_name;` before `shader_body`
with named 2D disk textures, the `fw_`, `fc_`, `pw_`, and `pc_` sampler
prefixes, and `float4 texsize_name;` (width, height, reciprocal width and
reciprocal height). It also accepts `rand00`–`rand15` and optional prefix
filters, e.g. `sampler_rand02_smalltiled` with `texsize_rand02`.

Set `MILKDROPVK_TEXTURE_DIR` to the original shared textures directory;
otherwise `./textures` is used. Named lookup tries that directory first,
then the directory of the loaded preset, matching names case-insensitively.
Extension priority is JPG, DDS, PNG, TGA, BMP, DIB; invalid or currently
unsupported candidates are skipped. Random selection uses the shared directory
and is retained within a preset load; reloading the same preset rerolls.
Identical requests across stages and filter aliases share the selected path.

Install SDL2_image for JPG, PNG, and TGA (pkg-config module `SDL2_image`).
BMP works without it. DDS, standalone DIB and arbitrary volume textures are
not guaranteed/supported by this stage. No mipmap generation yet; base level
only. Eight used external samplers per shader, 4096x4096 maximum dimensions,
64 MiB encoded file limit. Names are identifiers, not arbitrary paths.

The renderer uploads immutable RGBA8 UNORM textures via a staging buffer,
uses a separate Vulkan sampler for each declared filter/address combination,
and assigns stage-local descriptors. No changes to HDR output or the RGBA8
feedback path. The renderer deliberately does not substitute main feedback
for a missing asset: an unavailable texture disables only the affected stage,
with a `[texture]` diagnostic. A resize preserves loaded textures and a new
preset releases the old textures after device idle. The implementation does
not yet cache GPU images across preset changes, or deduplicate image memory
among aliases.

## Verification

```sh
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
export MILKDROPVK_TEXTURE_DIR="$PWD/tests/fixtures/milkdrop/pixel_shaders/external_assets"
env -u MILKDROPVK_HDR ./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_external_texture.milk --fps 120
```

Expected green: point clamp, point wrap, filtered wrap, filtered clamp and
texture dimensions all passed; red means a numerical mismatch. The shader
must report active, with four named texture load logs. The second fixture
`comp_random_texture.milk` should be solid blue or green, fixed for the life
of the preset and randomly selected on reload (a repeat is valid). A red
screen means an invalid size, and a missing-asset log indicates stage fallback.

CPU translation, naming and lookup tests do not prove Vulkan execution.
The full build, glslc and visual fixture checks remain to be done on a
Vulkan-capable development workstation.
