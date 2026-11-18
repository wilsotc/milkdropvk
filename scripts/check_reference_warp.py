#!/usr/bin/env python3
"""Check encoded source UVs against independent reference transform arithmetic."""
import argparse
import math
from pathlib import Path
from check_augmentation_order import read_ppm


def reference(u, v, width, height, t, local, raw=False):
    ax, ay = min(1, width/height), min(1, height/width)
    x, y = u*2-1, 1-v*2
    r = math.hypot(x*ax, y*ay) / math.hypot(ax, ay)
    xx, yy = .5+x*ax*.5, .5-y*ay*.5
    exp = 1.7 + (.35*xx if local else 0)
    dx = .04 + (.04*yy if local else 0)
    z = 1.3 ** (exp ** (2*r-1))
    s = (.5+x*ax/(2*z)-.39)/1.2+.39
    q = (.5-y*ay/(2*z)-.57)/.87+.57
    t *= .65
    a = 11.68+4*math.cos(1.413*t+10)
    b = 8.77+3*math.cos(1.113*t+7)
    c = 10.54+3*math.cos(1.233*t+3)
    d = 11.49+4*math.cos(.933*t+5)
    s += .0035*2.4*(math.sin(.333*t+(x*a-y*d)/1.35)+math.cos(.753*t-(x*b-y*c)/1.35))
    q += .0035*2.4*(math.cos(.375*t-(x*c+y*b)/1.35)+math.sin(.825*t+(x*a+y*d)/1.35))
    cs, sn = math.cos(.23), math.sin(.23)
    su = ((s-.39)*cs-(q-.57)*sn+.39-dx-.5)/ax+.5
    sv = ((s-.39)*sn+(q-.57)*cs+.57+.03-.5)/ay+.5
    if raw:
        return su,sv,0
    return tuple(round(max(0,min(1,k))*255) for k in (su,sv,0))


def check(image, frame, local):
    w,h,data=image
    errors=[]
    for iy in range(1,10):
        y=iy*h//10
        for ix in range(1,10):
            x=ix*w//10
            actual=data[(y*w+x)*3:(y*w+x)*3+3]
            expected=reference((x+.5)/w,(y+.5)/h,w,h,(frame-1)/60,local)
            errors.extend(abs(a-b) for a,b in zip(actual,expected))
    return max(errors), sum(errors)/len(errors)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory',type=Path)
    args=parser.parse_args()
    ok=True
    for mode in ('global','gpu','cpu'):
        for frame in (1,61):
            maximum,mean=check(read_ppm(args.directory/f'warp_reference_{mode}_{frame}.ppm'),frame,mode!='global')
            # Allow sub-grid interpolation and RGBA8 quantization differences.
            passed=maximum<=3 and mean<=1.0
            print(f"{'PASS' if passed else 'FAIL'}: {mode} frame={frame} max_delta={maximum} mean_abs={mean:.4f}")
            ok &= passed
    return 0 if ok else 1

if __name__=='__main__':
    raise SystemExit(main())
