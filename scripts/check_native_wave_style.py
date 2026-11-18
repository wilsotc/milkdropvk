#!/usr/bin/env python3
"""Check SDR Vulkan captures of native MilkDrop volume and color controls."""
import argparse
from check_augmentation_order import read_ppm


def peak(image):
    width, height, data = image
    # Mode 6 with silent PCM draws a horizontal line through screen center.
    # A small 2D window tolerates exact rasterization and 1-pixel placement.
    values = []
    for y in range(max(0,height//2-6), min(height,height//2+7)):
        for x in range(max(0,width//2-24), min(width,width//2+25)):
            i = (y*width+x)*3
            values.append(tuple(data[i:i+3]))
    return max(values, key=lambda rgb: rgb[1])


def check(raw, bright, half, silent, eel):
    if len({img[:2] for img in (raw,bright,half,silent,eel)}) != 1:
        raise ValueError('all captures must have matching dimensions')
    r,b,h,s,e = [peak(img) for img in (raw,bright,half,silent,eel)]
    return {
        'raw waveform is colored': r[1] >= 35 and r[0] < r[1] and r[2] < r[0],
        'brighten normalizes max RGB': b[1] > r[1]*1.6 and b[1] > 100,
        'volume midpoint halves opacity': 0.32*r[1] <= h[1] <= 0.68*r[1],
        'below start suppresses the wave': s[1] <= 4,
        'EEL wave_brighten overrides static setting': abs(e[1]-r[1]) <= 5,
    }


def synthetic(rgb, width=128, height=72):
    data = bytearray(width*height*3)
    for x in range(width//2-15,width//2+15):
        i = ((height//2)*width+x)*3
        data[i:i+3] = bytes(rgb)
    return width,height,bytes(data)


def self_test():
    good = [synthetic(x) for x in ((50,100,25),(125,250,62),(25,50,13),(0,0,0),(50,100,25))]
    if not all(check(*good).values()):
        raise AssertionError('valid synthetic wave captures rejected')
    bad = list(good)
    bad[1] = bad[0]
    if check(*bad)['brighten normalizes max RGB']:
        raise AssertionError('unbrightened waveform accepted as brightened')
    bad = list(good)
    bad[2] = bad[0]
    if check(*bad)['volume midpoint halves opacity']:
        raise AssertionError('unmodulated waveform accepted as half-opacity')
    print('PASS: synthetic native-wave color/alpha checker')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('captures', nargs='*', help='raw bright half silent eel PPM paths')
    parser.add_argument('--self-test', action='store_true')
    args = parser.parse_args()
    if args.self_test:
        self_test()
        return 0
    if len(args.captures) != 5:
        parser.error('requires five PPM paths: raw bright half silent eel')
    results = check(*(read_ppm(p) for p in args.captures))
    for name, passed in results.items():
        print(f"{'PASS' if passed else 'FAIL'}: {name}")
    return 0 if all(results.values()) else 1


if __name__ == '__main__':
    raise SystemExit(main())
