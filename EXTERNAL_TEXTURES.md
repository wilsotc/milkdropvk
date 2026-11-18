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
BMP works without it. Legacy DDS RGB/RGBA (16/24/32 bit channel masks),
DXT1/3/5 (BC1/2/3), and legacy DDS volumes are decoded into numeric RGBA8.
All mip levels supplied by the DDS are uploaded, with nearest or linear mip
filtering according to the sampler. Non-DDS textures and DDS assets with only
one mip do not yet generate additional levels. External `tex3D` requires a DDS
volume; `tex2D` requires a 2D asset. The file and shader dimensions must agree.
`texsize` reports width, height and reciprocals even for a volume.
Eight disk samplers per shader and twelve total including built-in noise
(see BUILTIN_NOISE.md), 4096x4096 maximum 2D dimensions,
256 cubed maximum volume dimensions, 64 MiB encoded and 128 MiB decoded DDS
limits. DX10 headers, cubemaps, standalone DIB and other DDS formats are not
supported. Top-level RGB pitch is honored; subsequent mips must be tightly
packed. Names are identifiers, not arbitrary paths.

The renderer uploads immutable RGBA8 UNORM 2D or 3D textures via a staging buffer,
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

## DDS validation

Install the original assets separately from the original preset pack:

```sh
git clone https://github.com/projectM-visualizer/presets-milkdrop-texture-pack.git ~/presets-milkdrop-texture-pack
export MILKDROPVK_TEXTURE_DIR="$HOME/presets-milkdrop-texture-pack/textures"
```

For the bundled numerical test, override the directory:

```sh
MILKDROPVK_TEXTURE_DIR="$PWD/tests/fixtures/milkdrop/pixel_shaders/external_assets" \
./build/milkdropvk --preset tests/fixtures/milkdrop/pixel_shaders/comp_dds_texture.milk --fps 120
```

At the default 1600x900 resolution, green verifies base-level point sampling,
volume slices, trilinear spatial interpolation between slices, stored mip
selection under large texture minification and texture dimensions. Red means
at least one check failed. CPU decoder tests cover compressed formats, malformed
headers, missing bytes and pitch. GPU compilation and display tests remain
necessary. This is not a complete DDS implementation.
