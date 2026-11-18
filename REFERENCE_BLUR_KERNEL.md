# Separable blur kernel compatibility

The original MilkDrop 2 filter uses eight bilinear samples horizontally and four
vertically; each direction has a total weight of 36.6. The range transformation
and UNORM saturation happen after the horizontal pass, before the vertical
pass filters the packed image. The first vertical pass alone applies the
square-root edge fade. Later levels filter the previous packed level and
remap to their own nested range. The previous-canvas temporal schedule is unchanged.

References: [MilkDrop source (Nullsoft, BSD-3-Clause)](https://github.com/WACUP/vis_milk2/blob/master/vis_milk2/milkdropfs.cpp),
[horizontal shader](https://github.com/clangen/milkdrop2-musikcube/blob/master/resources/Milkdrop2/data/blur1_ps.fx),
[vertical shader](https://github.com/clangen/milkdrop2-musikcube/blob/master/resources/Milkdrop2/data/blur2_ps.fx).
The implementation independently expresses the mathematical filter in GLSL and
C++. This update retains MilkDropVK's existing exposed level sizes (quarter,
eighth, sixteenth, floored), safe range policy and Vulkan pixel-center UV convention;
exact D3D9 rasterization and texture size alignment remain separate issues.

The three shader-visible textures still persist across submissions. Three
additional intermediate images and six compute descriptor sets per frame slot
implement the two passes; the existing barriers order every write and sample.

## GPU regression

From the repository root after building, run:

```bash
mkdir -p reports/fidelity
fixture=tests/fixtures/milkdrop/pixel_shaders/blur_reference_kernel.milk
env -u MILKDROPVK_HDR MILKDROPVK_PRESENT_CAPTURE=1 \
  MILKDROPVK_PRESENT_CAPTURE_FRAME=1 \
  MILKDROPVK_PRESENT_CAPTURE_PATH="$PWD/reports/fidelity/blur_kernel_source.ppm" \
  ./build/milkdropvk --preset "$fixture" --fps 60 --audit-frames 1
for level in 1 2 3; do
  env -u MILKDROPVK_HDR -u MILKDROPVK_PRESENT_CAPTURE \
    MILKDROPVK_BLUR_CAPTURE="comp:$level" MILKDROPVK_BLUR_CAPTURE_FRAME=2 \
    MILKDROPVK_BLUR_CAPTURE_PATH="$PWD/reports/fidelity/blur_kernel_l$level.ppm" \
    ./build/milkdropvk --preset "$fixture" --fps 60 --audit-frames 2
done
./build/blur_reference_capture reports/fidelity/blur_kernel_source.ppm \
  reports/fidelity/blur_kernel_l{1,2,3}.ppm
```

The source is the actual frame-1 presentation, using identity programmable
compositing and SDR. Frame 2 refreshes the blur of the frame-1 canvas. Compare
all RGB channels at all three levels, allowing small sampling and quantization
errors; do not interpret this as a comparison with an external renderer.
Rerun `check_blur_schedule.py` with fresh captures to protect temporal behavior.
