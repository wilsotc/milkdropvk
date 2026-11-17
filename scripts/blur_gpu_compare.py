#!/usr/bin/env python3
"""Compare Stage 10 GPU blur-image captures, not external pixel-fidelity references.

Reads the raw *encoded* RGB from Vulkan's blur pyramid. Useful for paired
single-variable `.milk` fixtures at the same submitted frame index. This tool
will not establish correctness by comparing unrelated screenshots or timelines.
"""
from __future__ import annotations
import argparse
from pathlib import Path


def read_ppm(path: Path) -> tuple[int, int, bytes]:
    # The renderer writes exactly P6\n<width> <height>\n255\n then RGB bytes.
    with path.open('rb') as stream:
        if stream.readline() != b'P6\n':
            raise ValueError(f'{path}: expected binary P6 PPM')
        dims = stream.readline().split()
        if len(dims) != 2 or any(not term.isdigit() for term in dims):
            raise ValueError(f'{path}: invalid dimensions')
        width, height = map(int, dims)
        if not 0 < width <= 32768 or not 0 < height <= 32768:
            raise ValueError(f'{path}: dimensions out of range')
        if stream.readline() != b'255\n':
            raise ValueError(f'{path}: invalid 8-bit maxval')
        payload = stream.read()
    if len(payload) != width*height*3:
        raise ValueError(f'{path}: wrong RGB payload size')
    return width, height, payload


def compare(a: Path, b: Path) -> dict[str, float | int]:
    aw, ah, aa = read_ppm(a)
    bw, bh, bb = read_ppm(b)
    if (aw, ah) != (bw, bh):
        raise ValueError(f'incompatible blur dimensions: {aw}x{ah} vs {bw}x{bh}')
    changed_pixels = 0
    absolute_sum = 0
    max_channel_delta = 0
    for i in range(0, len(aa), 3):
        diff = (abs(aa[i]-bb[i]), abs(aa[i+1]-bb[i+1]), abs(aa[i+2]-bb[i+2]))
        changed_pixels += int(any(diff))
        absolute_sum += sum(diff)
        max_channel_delta = max(max_channel_delta, *diff)
    pixels = aw*ah
    return {'width': aw, 'height': ah, 'changed_pixels': changed_pixels,
            'changed_fraction': changed_pixels/pixels,
            'mean_rgb_delta_8bit': absolute_sum/(pixels*3),
            'max_channel_delta_8bit': max_channel_delta}


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('reference', type=Path)
    ap.add_argument('candidate', type=Path)
    ap.add_argument('--expect-difference', action='store_true', help='fail if image has fewer changed pixels than --min-changed-fraction')
    ap.add_argument('--expect-identical', action='store_true', help='fail if any RGB pixels differ')
    ap.add_argument('--min-changed-fraction', type=float, default=0.0001)
    args = ap.parse_args()
    if args.expect_identical and args.expect_difference:
        ap.error('expectations are mutually exclusive')
    if not (0 < args.min_changed_fraction <= 1):
        ap.error('--min-changed-fraction must be within (0,1]')
    try:
        r = compare(args.reference, args.candidate)
    except (ValueError, OSError) as e:
        ap.error(str(e))
    print(f"[blur-gpu] {r['width']}x{r['height']} changed={r['changed_pixels']} "
          f"({100*r['changed_fraction']:.3f}%) mean_abs_delta={r['mean_rgb_delta_8bit']:.4f}/255 "
          f"max_channel_delta={r['max_channel_delta_8bit']}/255")
    if args.expect_identical and r['changed_pixels'] != 0:
        print('[blur-gpu] FAILED: expected matching GPU pixels')
        return 1
    if args.expect_difference and r['changed_fraction'] < args.min_changed_fraction:
        print('[blur-gpu] FAILED: the expected GPU pixel difference was not observed')
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
