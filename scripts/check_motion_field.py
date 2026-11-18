#!/usr/bin/env python3
"""Validate isolated motion-vector geometry on both Vulkan mesh paths."""
import argparse
from check_augmentation_order import read_ppm


def green_fraction(image, lo, hi):
    w, h, data = image
    xs = range(int(w*lo), int(w*hi))
    ys = range(h//2-3, h//2+4)
    def green(x, y):
        k = (y*w+x)*3
        r, g, b = data[k:k+3]
        return g > 100 and r < 50 and b < 50
    return sum(any(green(x,y) for y in ys) for x in xs) / max(1,len(xs))


def check(control, gpu, cpu):
    # Anchors at 1/7 and 5/7; negative dx varies linearly with x, giving a
    # leftward first line and a rightward second line. Identity fragment
    # warp isolates geometry from subsequent movement of the canvas.
    intervals = ((0.06,0.12), (0.735,0.77))
    opposite = ((0.17,0.23), (0.64,0.69))
    anchors = ((0.135,0.15),(0.705,0.725))
    results = {'control retains minimum markers': all(green_fraction(control,*a) > 0 for a in anchors),
               'control has no long trails': all(green_fraction(control,*a) < 0.05 for a in intervals)}
    for name,image in [('GPU mesh',gpu),('CPU mesh',cpu)]:
        results[f'{name}: both local displacements'] = all(green_fraction(image,*a) > 0.8 for a in intervals)
        results[f'{name}: reverse direction, not forward'] = all(green_fraction(image,*a) < 0.05 for a in opposite)
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('control','gpu','cpu'):
        parser.add_argument(name)
    args=parser.parse_args()
    results=check(*(read_ppm(getattr(args,n)) for n in ('control','gpu','cpu')))
    for label,passed in results.items():
        print(f"{'PASS' if passed else 'FAIL'}: {label}")
    return 0 if all(results.values()) else 1

if __name__=='__main__':
    raise SystemExit(main())
