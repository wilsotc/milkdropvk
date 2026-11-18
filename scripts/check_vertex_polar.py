#!/usr/bin/env python3
"""Check the stage-specific vertex polar inputs in three actual GPU captures."""
import argparse
import bisect
import math
from pathlib import Path
from check_augmentation_order import read_ppm


def polar(u, v, w, h, warp):
    x = (2*u-1)*min(1,w/h)
    y = (2*v-1)*min(1,h/w)
    if warp:
        y = -y
    angle = math.atan2(y,x) if x or y else 0
    radius = math.hypot(x,y)
    if not warp:
        radius /= math.hypot(min(1,w/h),min(1,h/w))
        angle %= math.tau
    return radius, angle


def mix_triangle(fx, fy, nodes, diagonal):
    # Nodes ordered upper left, upper right, lower left, lower right.
    if diagonal:
        weights = (1-fx,fx-fy,0,fy) if fx>=fy else (1-fy,0,fy-fx,fx)
    else:
        weights = (1-fx-fy,fx,fy,0) if fx+fy<=1 else (0,1-fy,1-fx,fx+fy-1)
    return tuple(sum(a*b[k] for a,b in zip(weights,nodes)) for k in range(2))


def warp_grid(u,v,w,h):
    i,j=min(int(u*4),3),min(int(v*4),3)
    nodes=[]
    for x,y in ((i,j),(i+1,j),(i,j+1),(i+1,j+1)):
        r,a=polar(x/4,y/4,w,h,True)
        if y==2 and x<2:
            a=math.pi if j<2 else -math.pi
        nodes.append((r,a))
    r,a=mix_triangle(u*4-i,v*4-j,nodes,False)
    return r*.75,.5+a/math.tau,0


def squash(i,n):
    return .5+.5*(2*i/n-1)**3


X=[squash(i,30) for i in range(31)]
Y=[squash(i,22) for i in range(23)]


def comp_grid(u,v,w,h):
    i,j=min(bisect.bisect_right(X,u)-1,29),min(bisect.bisect_right(Y,v)-1,21)
    fx,fy=(u-X[i])/(X[i+1]-X[i]),(v-Y[j])/(Y[j+1]-Y[j])
    left,top=i<15,j<11
    # Logical cells at >= half map to the duplicated axis on its far side.
    ix,iy=i+(not left),j+(not top)
    diagonal=(int(left)+int(top)+int(ix==16 and iy==12))%2==1
    nodes=[]
    for a,b in ((0,0),(1,0),(0,1),(1,1)):
        sx,sy=ix+a,iy+b
        r,ang=polar(X[i+a],Y[j+b],w,h,False)
        if sx in (15,16):
            if sy<11: ang=1.5*math.pi
            elif sy==11: ang=(1.25 if sx==15 else 1.75)*math.pi
            elif sy==12: ang=(.75 if sx==15 else .25)*math.pi
            else: ang=.5*math.pi
        elif sy in (11,12):
            ang=math.pi if sx<15 else (math.tau if sy==11 else 0)
        nodes.append((r,ang))
    r,a=mix_triangle(fx,fy,nodes,diagonal)
    return r,a/math.tau,0


def analytic(u,v,w,h,warp):
    r,a=polar(u,v,w,h,warp)
    return (r*.75,.5+a/math.tau,0) if warp else (r,a/math.tau,0)


def rgb(values):
    return tuple(round(max(0,min(1,c))*255) for c in values)


def check(image,warp):
    w,h,data=image
    interp=warp_grid if warp else comp_grid
    errors=[]; analytic_errors=[]
    # Broad coverage plus points directly adjacent to the angle seams.
    points={(int(w*i/40),int(h*j/40)) for i in range(1,40) for j in range(1,40)}
    points.update((int(w*i/16),h//2+d) for i in range(1,16) for d in (-3,-2,-1,0,1,2))
    points.update((w//2+dx,h//2+dy) for dx in range(-8,9) for dy in range(-8,9))
    for x,y in points:
        u,v=(x+.5)/w,(y+.5)/h
        actual=data[(y*w+x)*3:(y*w+x)*3+3]
        expected=rgb(interp(u,v,w,h))
        old=rgb(analytic(u,v,w,h,warp))
        errors.extend(abs(a-b) for a,b in zip(actual,expected))
        analytic_errors.extend(abs(a-b) for a,b in zip(actual,old))
    return max(errors),sum(errors)/len(errors),max(analytic_errors)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory',type=Path)
    directory=parser.parse_args().directory
    ok=True
    for mode in ('warp_gpu','warp_cpu','comp'):
        maximum,mean,old=check(read_ppm(directory/f'vertex_polar_{mode}.ppm'),mode!='comp')
        passed=maximum<=3 and mean<=0.8 and old>=5
        print(f"{'PASS' if passed else 'FAIL'}: {mode} max_delta={maximum} mean_abs={mean:.4f} analytic_max_delta={old}")
        ok &= passed
    return 0 if ok else 1


if __name__=='__main__':
    raise SystemExit(main())
