#!/usr/bin/env python3
"""Validate the temporal age of blur in deterministic SDR captures."""
import argparse
from pathlib import Path
from check_augmentation_order import read_ppm

# R = new warp color, G = composite's refreshed previous-canvas blur,
# B = the warp's retained blur. For warp-only G is the retained blur.
EXPECTED = {
    'both_1': (191, 0, 0),
    'both_2': (191, 191, 0),
    'both_3': (191, 191, 191),
    'both_4': (191, 191, 191),
    'warp_only_1': (191, 0, 0),
    'warp_only_2': (191, 0, 0),
    'warp_only_3': (191, 191, 0),
    'composite_only_1': (191, 0, 0),
    'composite_only_2': (191, 191, 0),
}


def matches(image, expected):
    w, h, data = image
    # Probe several interior locations, away from rasterization edges.
    for y in (h//4, h//2, 3*h//4):
        for x in (w//4, w//2, 3*w//4):
            i = (y*w+x)*3
            if any(abs(a-b)>4 for a,b in zip(data[i:i+3],expected)):
                return False
    return True


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    args=parser.parse_args()
    passed=True
    for name,expected in EXPECTED.items():
        ok=matches(read_ppm(args.directory / f'blur_schedule_{name}.ppm'),expected)
        print(f"{'PASS' if ok else 'FAIL'}: {name} expected RGB {expected}")
        passed &= ok
    return 0 if passed else 1


if __name__=='__main__':
    raise SystemExit(main())
