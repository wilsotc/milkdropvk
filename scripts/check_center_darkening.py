#!/usr/bin/env python3
"""Check deterministic SDR captures of the classic center-darkening effect."""
import argparse
from check_augmentation_order import read_ppm


def sample(image, x, y):
    w, h, data = image
    offset = (y * w + x) * 3
    return data[offset:offset+3]


def check(off, on, authored, persisted):
    if len({image[:2] for image in (off, on, authored, persisted)}) != 1:
        raise ValueError('captures must have identical dimensions')
    w, h = off[:2]
    cx, cy = w // 2, h // 2
    # The off capture is an opaque uniform gray shape. Compare colors rather
    # than assume a particular swapchain transfer function.
    baseline = sample(off, cx, cy)
    outside = (w // 4, h // 4)
    def near(a, b, tolerance=4):
        return all(abs(x-y) <= tolerance for x,y in zip(a,b))
    def darker(a, b, minimum=8):
        return all(x <= y-minimum for x,y in zip(a,b))
    def localized(image):
        return (darker(sample(image,cx,cy), sample(image,*outside)) and
                near(sample(image,*outside), baseline))
    # At half the vertical radius the attenuation should be intermediate.
    middle = sample(on,cx,cy+max(1,int(h*0.0125)))
    center = sample(on,cx,cy)
    return {
        'disabled center is uniform gray': min(baseline) > 80 and
            max(baseline)-min(baseline) <= 3 and near(baseline,sample(off,*outside)),
        'enabled center darkens locally': localized(on),
        'center opacity falls toward edge': all(c+2 < m < b-2 for c,m,b in zip(center,middle,baseline)),
        'authored composite sees dimmed feedback': localized(authored) and near(sample(authored,cx,cy),center,6),
        'dimming persists after EEL disables it': localized(persisted),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('off', 'on', 'authored', 'persisted'):
        parser.add_argument(name)
    args = parser.parse_args()
    results = check(*(read_ppm(getattr(args,name)) for name in ('off','on','authored','persisted')))
    for name, passed in results.items():
        print(f"{'PASS' if passed else 'FAIL'}: {name}")
    return 0 if all(results.values()) else 1


if __name__ == '__main__':
    raise SystemExit(main())
