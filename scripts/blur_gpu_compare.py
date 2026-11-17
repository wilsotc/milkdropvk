#!/usr/bin/env python3
"""Compare deterministic GPU blur captures, not external pixel-fidelity references.

Reads the raw *encoded* RGB from Vulkan's blur pyramid. Useful for paired
single-variable `.milk` fixtures at the same submitted frame index. This tool
will not establish correctness by comparing unrelated screenshots or timelines.
"""
from __future__ import annotations
import argparse
import math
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



def parse_decode_range(value: str) -> tuple[float, float]:
    """Validate the effective/nested range actually used for the selected level."""
    pieces = value.split(',')
    if len(pieces) != 2:
        raise ValueError('decoded range must be MIN,MAX (such as 0.2,0.85)')
    try:
        low, high = map(float, pieces)
    except ValueError as e:
        raise ValueError('decoded range must contain two numbers') from e
    if not (math.isfinite(low) and math.isfinite(high) and
            0 <= low < high <= 1):
        raise ValueError('decoded range must satisfy 0 <= MIN < MAX <= 1')
    return low, high


def compare_decoded(a: Path, b: Path, reference_range: tuple[float,float],
                    candidate_range: tuple[float,float]) -> dict[str, object]:
    """Compare decoded colors, since raw packed RGBA8 has range-dependent units."""
    aw, ah, aa = read_ppm(a)
    bw, bh, bb = read_ppm(b)
    if (aw, ah) != (bw, bh):
        raise ValueError(f'incompatible blur dimensions: {aw}x{ah} vs {bw}x{bh}')
    ref_means = [0.0] * 3
    candidate_means = [0.0] * 3
    sum_delta = 0.0
    for i in range(0, len(aa), 3):
        for channel in range(3):
            x = reference_range[0] + (reference_range[1] - reference_range[0]) * aa[i+channel] / 255.0
            y = candidate_range[0] + (candidate_range[1] - candidate_range[0]) * bb[i+channel] / 255.0
            ref_means[channel] += x
            candidate_means[channel] += y
            sum_delta += abs(x - y)
    pixel_count = aw * ah
    return {'reference_mean': tuple(v/pixel_count for v in ref_means),
            'candidate_mean': tuple(v/pixel_count for v in candidate_means),
            'mean_abs_delta': sum_delta / (pixel_count*3)}



def spatial_compare(a: Path, b: Path, *,
                    region: tuple[float, float, float, float] = (0.0, 0.0, 1.0, 1.0),
                    tolerance_8bit: int = 1) -> dict[str, object]:
    """Describe *where* the GPU images differ, and which way equal-range bytes move.

    3x3 bins and bounding boxes use packed-value changes (>0), not a visual
    fidelity metric. Signed results ignore changes of at most `tolerance_8bit`
    per channel to avoid overclaiming sub-LSB numerical noise. Sign is valid
    for decoded brightness only when both images share the same packed range.

    The normalized region uses pixel-center coordinates; boundaries are
    inclusive on the low side and exclusive on the high side, except 1.0.
    """
    if not all(math.isfinite(v) for v in region) or not (
        0.0 <= region[0] < region[2] <= 1.0 and
        0.0 <= region[1] < region[3] <= 1.0
    ):
        raise ValueError('region must be X0,Y0,X1,Y1 within [0,1], X0<X1 and Y0<Y1')
    if not isinstance(tolerance_8bit, int) or not 0 <= tolerance_8bit <= 255:
        raise ValueError('direction tolerance must be an integer within [0,255]')
    width, height, ref = read_ppm(a)
    candidate_width, candidate_height, candidate = read_ppm(b)
    if (width, height) != (candidate_width, candidate_height):
        raise ValueError(f'incompatible blur dimensions: {width}x{height} vs '
                         f'{candidate_width}x{candidate_height}')
    bins = [0] * 9
    bbox = [width, height, -1, -1]
    changed = 0
    in_region_changed = 0
    in_region_darker = 0
    darker_channels = 0
    brighter_channels = 0
    unchanged_channels = 0
    darker_pixels = 0
    brighter_pixels = 0
    sum_positive = 0
    sum_negative = 0
    for y in range(height):
        for x in range(width):
            index = (y * width + x) * 3
            deltas = [ref[index + c] - candidate[index + c] for c in range(3)]
            in_region = (region[0] <= (x + 0.5) / width < region[2] and
                         region[1] <= (y + 0.5) / height < region[3])
            is_darker = any(d > tolerance_8bit for d in deltas)
            is_brighter = any(d < -tolerance_8bit for d in deltas)
            darker_pixels += is_darker
            brighter_pixels += is_brighter
            in_region_darker += in_region and is_darker
            for delta in deltas:
                if delta > tolerance_8bit:
                    darker_channels += 1
                    sum_positive += delta
                elif delta < -tolerance_8bit:
                    brighter_channels += 1
                    sum_negative -= delta
                else:
                    unchanged_channels += 1
            if any(deltas):
                changed += 1
                in_region_changed += in_region
                bbox[0] = min(bbox[0], x)
                bbox[1] = min(bbox[1], y)
                bbox[2] = max(bbox[2], x)
                bbox[3] = max(bbox[3], y)
                bins[min(2, 3 * y // height) * 3 + min(2, 3 * x // width)] += 1
    return {
        'width': width, 'height': height,
        'changed_pixels': changed,
        'bbox': tuple(bbox) if changed else None,  # inclusive pixel coordinates
        'change_bins_3x3': tuple(bins),
        'region_changed_pixels': in_region_changed,
        'region_darker_pixels': in_region_darker,
        'darker_pixels': darker_pixels,
        'brighter_pixels': brighter_pixels,
        'darker_channels': darker_channels,
        'brighter_channels': brighter_channels,
        'unchanged_channels': unchanged_channels,
        'total_darkening_8bit': sum_positive,
        'total_brightening_8bit': sum_negative,
    }


def parse_channels(value: str) -> tuple[int, ...]:
    """Parse a nonempty unique subset of r, g, b; accept `rgb` or `r,g,b`."""
    letters = value.lower().replace(',', '').replace(' ', '')
    if not letters or any(c not in 'rgb' for c in letters) or len(set(letters)) != len(letters):
        raise ValueError('channels must be a nonempty, non-repeating subset of r,g,b')
    return tuple('rgb'.index(channel) for channel in letters)


def channel_compare(a: Path, b: Path, *, tolerance_8bit: int = 1) -> dict[str, object]:
    """Count per-channel GPU packed-byte changes larger than a fixed tolerance.

    This checks channel isolation only when both captures have identical blur
    packing ranges and use the same input conditions. It is not a perceptual
    comparison, a color-space conversion or an assertion about reference pixels.
    """
    if not isinstance(tolerance_8bit, int) or not 0 <= tolerance_8bit <= 255:
        raise ValueError('channel tolerance must be within [0,255]')
    width, height, aa = read_ppm(a)
    bw, bh, bb = read_ppm(b)
    if (width, height) != (bw, bh):
        raise ValueError(f'incompatible blur dimensions: {width}x{height} vs {bw}x{bh}')
    counts = [0, 0, 0]
    abs_sum = [0, 0, 0]
    max_delta = [0, 0, 0]
    for i in range(0, len(aa), 3):
        for c in range(3):
            diff = abs(aa[i+c] - bb[i+c])
            counts[c] += int(diff > tolerance_8bit)
            abs_sum[c] += diff
            max_delta[c] = max(max_delta[c], diff)
    return {'changed_pixels_by_channel': tuple(counts),
            'mean_abs_delta_8bit_by_channel': tuple(v/(width*height) for v in abs_sum),
            'max_delta_8bit_by_channel': tuple(max_delta),
            'tolerance_8bit': tolerance_8bit}


def parse_region(value: str) -> tuple[float, float, float, float]:
    pieces = value.split(',')
    if len(pieces) != 4:
        raise ValueError('region must be X0,Y0,X1,Y1 in normalized coordinates')
    try:
        result = tuple(map(float, pieces))
    except ValueError as e:
        raise ValueError('region must contain four numbers') from e
    if not all(math.isfinite(v) for v in result) or not (
        0 <= result[0] < result[2] <= 1 and
        0 <= result[1] < result[3] <= 1
    ):
        raise ValueError('region must satisfy 0<=X0<X1<=1 and 0<=Y0<Y1<=1')
    return result


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('reference', type=Path)
    ap.add_argument('candidate', type=Path)
    ap.add_argument('--expect-difference', action='store_true', help='fail if image has fewer changed pixels than --min-changed-fraction')
    ap.add_argument('--expect-identical', action='store_true', help='fail if any RGB pixels differ')
    ap.add_argument('--min-changed-fraction', type=float, default=0.0001)
    ap.add_argument('--decoded-reference-range', metavar='MIN,MAX',
                    help='effective (nested) blur range for reference PPM')
    ap.add_argument('--decoded-candidate-range', metavar='MIN,MAX',
                    help='effective (nested) blur range for candidate PPM')
    ap.add_argument('--spatial-report', action='store_true',
                    help='report changed-pixel bounding box and 3x3 change distribution')
    ap.add_argument('--expect-darkening', action='store_true',
                    help='require a decrease in the selected ROI, with no significant RGB increase anywhere')
    ap.add_argument('--region', metavar='X0,Y0,X1,Y1', default='0,0,1,1',
                    help='normalized pixel-center ROI for --expect-darkening; default full image')
    ap.add_argument('--direction-tolerance-8bit', type=int, default=1,
                    help='ignore per-channel changes of this many packed LSBs for direction checks (default 1)')
    ap.add_argument('--channel-report', action='store_true',
                    help='show per-channel packed RGB change counts, mean and maximum deltas')
    ap.add_argument('--expect-only-channels', metavar='RGB_SUBSET',
                    help='require each named channel to change, and all others to stay within tolerance')
    ap.add_argument('--expect-channels-changed', metavar='RGB_SUBSET',
                    help='require each named channel to change (other channels unrestricted)')
    ap.add_argument('--channel-tolerance-8bit', type=int, default=1,
                    help='ignore packed-byte changes <= this many LSB for channel checks (default 1)')
    args = ap.parse_args()
    channel_expectations = [v for v in (args.expect_only_channels, args.expect_channels_changed) if v]
    if len(channel_expectations) > 1:
        ap.error('select only one channel assertion')
    if args.expect_identical and channel_expectations:
        ap.error('--expect-identical conflicts with channel-change assertions')
    if not 0 <= args.channel_tolerance_8bit <= 255:
        ap.error('--channel-tolerance-8bit must be in [0,255]')
    try:
        requested_channels = parse_channels(channel_expectations[0]) if channel_expectations else ()
    except ValueError as e:
        ap.error(str(e))
    if args.expect_identical and (args.expect_difference or args.expect_darkening):
        ap.error('--expect-identical cannot be combined with expected differences or darkening')
    if bool(args.decoded_reference_range) != bool(args.decoded_candidate_range):
        ap.error('provide both decoded ranges, or neither')
    if args.expect_darkening and not args.decoded_reference_range:
        ap.error('--expect-darkening requires both decoded ranges to verify that they are identical')
    if args.direction_tolerance_8bit < 0 or args.direction_tolerance_8bit > 255:
        ap.error('--direction-tolerance-8bit must be in [0,255]')
    try:
        region = parse_region(args.region)
    except ValueError as e:
        ap.error(str(e))
    if not (0 < args.min_changed_fraction <= 1):
        ap.error('--min-changed-fraction must be within (0,1]')
    try:
        r = compare(args.reference, args.candidate)
    except (ValueError, OSError) as e:
        ap.error(str(e))
    print(f"[blur-gpu] {r['width']}x{r['height']} changed={r['changed_pixels']} "
          f"({100*r['changed_fraction']:.3f}%) mean_abs_delta={r['mean_rgb_delta_8bit']:.4f}/255 "
          f"max_channel_delta={r['max_channel_delta_8bit']}/255 (PACKED bytes)")
    if args.decoded_reference_range:
        try:
            reference_range = parse_decode_range(args.decoded_reference_range)
            candidate_range = parse_decode_range(args.decoded_candidate_range)
            decoded = compare_decoded(args.reference, args.candidate,
                                      reference_range, candidate_range)
        except (ValueError, OSError) as e:
            ap.error(str(e))
        fmt = lambda rgb: ','.join(f'{component:.5f}' for component in rgb)
        print(f"[blur-gpu] DECODED ref_mean={fmt(decoded['reference_mean'])} "
              f"candidate_mean={fmt(decoded['candidate_mean'])} "
              f"mean_abs_delta={decoded['mean_abs_delta']:.5f} (0..1 color units)")
    if args.channel_report or channel_expectations:
        # A raw packed-channel invariant makes sense only for identically
        # encoded images; reject known different ranges if supplied.
        if args.decoded_reference_range and reference_range != candidate_range:
            ap.error('channel comparisons require identical packed blur ranges')
        try:
            channel = channel_compare(args.reference, args.candidate,
                                      tolerance_8bit=args.channel_tolerance_8bit)
        except (ValueError, OSError) as e:
            ap.error(str(e))
        fmt_rgb = lambda data: ','.join(str(v) for v in data)
        print('[blur-gpu] CHANNELS changed_pixels_r,g,b='
              + fmt_rgb(channel['changed_pixels_by_channel'])
              + ' mean_abs_delta_r,g,b='
              + ','.join(f'{v:.4f}' for v in channel['mean_abs_delta_8bit_by_channel'])
              + ' max_delta_r,g,b='
              + fmt_rgb(channel['max_delta_8bit_by_channel'])
              + f" (tolerance={args.channel_tolerance_8bit} packed LSB)")
        if channel_expectations:
            counts = channel['changed_pixels_by_channel']
            missing = [c for c in requested_channels if counts[c] == 0]
            unexpected = [c for c in range(3) if c not in requested_channels and counts[c] > 0] \
                if args.expect_only_channels else []
            if missing or unexpected:
                labels = 'rgb'
                print('[blur-gpu] FAILED: channel-isolation invariant; '
                      + f"missing={','.join(labels[c] for c in missing) or 'none'} "
                      + f"unexpected={','.join(labels[c] for c in unexpected) or 'none'}")
                return 1
    if args.spatial_report or args.expect_darkening:
        try:
            spatial = spatial_compare(args.reference, args.candidate,
                                      region=region,
                                      tolerance_8bit=args.direction_tolerance_8bit)
        except (ValueError, OSError) as e:
            ap.error(str(e))
        bbox = spatial['bbox']
        direction_context = ('decoded-brightness direction (identical ranges)'
                             if args.decoded_reference_range and reference_range == candidate_range
                             else 'PACKED byte direction only')
        print(f"[blur-gpu] SPATIAL bbox_inclusive={bbox if bbox else 'none'} "
              f"changed_in_roi={spatial['region_changed_pixels']} "
              f"darker_pixels={spatial['darker_pixels']} "
              f"brighter_pixels={spatial['brighter_pixels']} "
              f"(tolerance={args.direction_tolerance_8bit} packed LSB; {direction_context})")
        bins = spatial['change_bins_3x3']
        print('[blur-gpu] CHANGE 3x3 rows(top-to-bottom): '
              + ' / '.join(','.join(str(v) for v in bins[i:i+3])
                           for i in (0, 3, 6)))
        if args.expect_darkening:
            # Equal min/max values make packed byte order identical to
            # decoded brightness order. Refuse to test monotonicity across
            # distinct encodings even though the images are comparable.
            if reference_range != candidate_range:
                ap.error('--expect-darkening requires identical effective decoded ranges')
            if not spatial['region_darker_pixels'] or spatial['brighter_pixels']:
                print('[blur-gpu] FAILED: expected at least one darker pixel '
                      'inside ROI and no significantly brighter pixels anywhere')
                return 1
    if args.expect_identical and r['changed_pixels'] != 0:
        print('[blur-gpu] FAILED: expected matching GPU pixels')
        return 1
    if args.expect_difference and r['changed_fraction'] < args.min_changed_fraction:
        print('[blur-gpu] FAILED: the expected GPU pixel difference was not observed')
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
