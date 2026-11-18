#!/usr/bin/env python3
"""Check the three SDR P6 captures produced by the augmentation-order fixtures."""
import argparse
from pathlib import Path


def read_ppm(path):
    # The renderer's present probe emits exactly this three-line P6 header.
    with Path(path).open('rb') as stream:
        if stream.readline().strip() != b'P6':
            raise ValueError(f'{path}: expected a P6 capture')
        width, height = map(int, stream.readline().split())
        if stream.readline().strip() != b'255' or width < 80 or height < 80:
            raise ValueError(f'{path}: expected an 8-bit capture at least 80x80')
        data = stream.read()
        if len(data) != width * height * 3:
            raise ValueError(f'{path}: incorrect pixel data length')
    return width, height, data


def check_order(image):
    w, h, data = image

    def pixel(x, y):
        offset = (y * w + x) * 3
        return data[offset:offset + 3]

    def color(x, y, target):
        return all((v > 200 if t else v < 55)
                   for v, t in zip(pixel(x, y), target))

    # Detect the actual horizontal raster rows away from the intersection.
    # Lines are four-pass desktop raster lines, not exactly centered pixels.
    rows = [y for y in range(h // 2 - 5, h // 2 + 6)
            if color(w // 4, y, (0, 1, 0))]
    center_x = range(w // 2 - max(5, w // 1000), w // 2 + max(5, w // 1000) + 1)
    return {
        'red shape interior': color(w // 4, h // 4, (1, 0, 0)),
        'green custom wave above shape': bool(rows),
        'blue native wave above custom wave': any(color(x, y, (0, 0, 1))
                                                   for y in rows for x in center_x),
        'yellow border above both waves': bool(rows) and all(
            color(w // 50, y, (1, 1, 0)) and color(w // 2, h // 50, (1, 1, 0))
            for y in rows),
    }


def check_motion(zero, hold):
    return {
        'decay zero removes motion vectors': max(zero[2]) <= 2,
        'nonzero decay retains green motion vectors': any(
            g > 40 and g > r + 20 and g > b + 20
            for r, g, b in zip(hold[2][::3], hold[2][1::3], hold[2][2::3])),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('order', type=Path)
    parser.add_argument('zero', type=Path)
    parser.add_argument('hold', type=Path)
    args = parser.parse_args()
    results = check_order(read_ppm(args.order))
    results.update(check_motion(read_ppm(args.zero), read_ppm(args.hold)))
    for name, passed in results.items():
        print(f"{'PASS' if passed else 'FAIL'}: {name}")
    return 0 if all(results.values()) else 1


if __name__ == '__main__':
    raise SystemExit(main())
