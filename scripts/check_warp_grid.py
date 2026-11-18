#!/usr/bin/env python3
"""Verify full vertex UV interpolation using deliberately coarse 4x3 meshes."""
import argparse
from pathlib import Path
from check_reference_warp import reference
from check_augmentation_order import read_ppm

COLS, ROWS = 4, 3


def grid_uv(u, v, width, height, time, local):
    x, y = u*COLS, v*ROWS
    i, j = min(int(x), COLS-1), min(int(y), ROWS-1)
    fx, fy = x-i, y-j
    if fx+fy <= 1:
        nodes = ((i,j,1-fx-fy),(i+1,j,fx),(i,j+1,fy))
    else:
        nodes = ((i,j+1,1-fx),(i+1,j,1-fy),(i+1,j+1,fx+fy-1))
    result = [0.,0.,0.]
    for a,b,weight in nodes:
        for k,channel in enumerate(reference(a/COLS,b/ROWS,width,height,time,local,raw=True)):
            result[k] += weight*channel
    return tuple(round(max(0,min(1,k))*255) for k in result)


def check(image, frame, local):
    w,h,data=image
    errors=[]
    analytic_errors=[]
    for iy in range(1,20):
        y=iy*h//20
        for ix in range(1,20):
            x=ix*w//20
            u,v=(x+.5)/w,(y+.5)/h
            actual=data[(y*w+x)*3:(y*w+x)*3+3]
            expected=grid_uv(u,v,w,h,(frame-1)/60,local)
            analytic=reference(u,v,w,h,(frame-1)/60,local)
            errors.extend(abs(a-b) for a,b in zip(actual,expected))
            analytic_errors.extend(abs(a-b) for a,b in zip(actual,analytic))
    return max(errors),sum(errors)/len(errors),max(analytic_errors)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory',type=Path)
    args=parser.parse_args()
    ok=True
    for mode in ('global_gpu','global_cpu','local_gpu','local_cpu'):
        for frame in (1,61):
            maximum,mean,analytic=check(read_ppm(args.directory/f'warp_grid_{mode}_{frame}.ppm'),frame,mode.startswith('local'))
            passed=maximum<=3 and mean<=0.8 and analytic>=5
            print(f"{'PASS' if passed else 'FAIL'}: {mode} frame={frame} max_delta={maximum} mean_abs={mean:.4f} analytic_max_delta={analytic}")
            ok &= passed
    return 0 if ok else 1

if __name__=='__main__':
    raise SystemExit(main())
