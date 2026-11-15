#!/usr/bin/env python3
"""Compare matched projectMSDL/MilkDropVK frame sequences and make HTML galleries.

Image metrics are objective *measurements of image difference*; they are NOT
proof of renderer fidelity without exact audio/clock/RNG/frame-history matching.
"""
from __future__ import annotations

import argparse
from contextlib import redirect_stdout
import csv
from html import escape
import io
import json
import math
from pathlib import Path
import statistics

from compare_preset_frames import compare


def descriptors(image):
    from PIL import ImageFilter, ImageStat
    gray = image.convert('L').resize((160, 90))
    pixels = list(gray.get_flattened_data() if hasattr(gray, 'get_flattened_data') else gray.getdata())
    # Bright-pixel mass centroid detects a central tunnel vs off-centre oval.
    weights = [max(0, pixel - 16) for pixel in pixels]
    mass = sum(weights)
    cx = sum((i % 160) * weight for i, weight in enumerate(weights)) / (mass * 159) if mass else None
    cy = sum((i // 160) * weight for i, weight in enumerate(weights)) / (mass * 89) if mass else None
    # Measure the center hole versus the bright surround separately. These
    # descriptors help diagnose circular-vs-horizontal waveform regressions.
    center = []
    annulus = []
    radial_sum = [0.0] * 8
    radial_n = [0] * 8
    for i, pixel in enumerate(pixels):
        x = ((i % 160) - 79.5) / 79.5
        y = ((i // 160) - 44.5) / 44.5
        radius = math.hypot(x, y)
        if radius <= 0.28:
            center.append(pixel)
        elif .42 <= radius <= .80:
            annulus.append(pixel)
        radial_bin = min(7, int(radius * 8))
        radial_sum[radial_bin] += pixel
        radial_n[radial_bin] += 1
    center_luma = sum(center) / len(center)
    outer_luma = sum(annulus) / len(annulus)
    edges = gray.filter(ImageFilter.FIND_EDGES)
    edge_mean = ImageStat.Stat(edges).mean[0]
    return {
        'luminance_center_x_fraction': round(cx, 5) if cx is not None else None,
        'luminance_center_y_fraction': round(cy, 5) if cy is not None else None,
        'mean_edge_magnitude': round(edge_mean, 4),
        'mean_luma': round(ImageStat.Stat(gray).mean[0], 4),
        'center_luma': round(center_luma, 4),
        'outer_annulus_luma': round(outer_luma, 4),
        'center_to_outer_luma_ratio': round(center_luma / outer_luma, 4) if outer_luma else None,
        'radial_luminance_profile_8_bins': [round(radial_sum[i] / radial_n[i], 4) if radial_n[i] else None for i in range(8)],
    }


def compare_pair(reference: Path, candidate: Path, output: Path, *,
                 reference_engine: str = "projectMSDL", candidate_engine: str = "MilkDropVK") -> dict:
    from PIL import Image
    ref_manifest = json.loads((reference / 'manifest.json').read_text())
    cand_manifest = json.loads((candidate / 'manifest.json').read_text())
    for field in ('preset_sha256', 'audio_sha256', 'window_pixels', 'mesh', 'fps'):
        if ref_manifest[field] != cand_manifest[field]:
            raise ValueError(f'{field} mismatch: {ref_manifest[field]} != {cand_manifest[field]}')
    ref_frames = {f['requested_seconds']: f for f in ref_manifest['frames']}
    cand_frames = {f['requested_seconds']: f for f in cand_manifest['frames']}
    if not ref_frames or ref_frames.keys() != cand_frames.keys():
        raise ValueError('captured frame timestamps do not match')
    if ref_manifest.get('status') != 'captured' or cand_manifest.get('status') != 'captured':
        raise ValueError('both capture runs must have status=captured')

    output.mkdir(parents=True, exist_ok=True)
    rows = []
    for seconds in sorted(ref_frames):
        ref_img = reference / ref_frames[seconds]['file']
        cand_img = candidate / cand_frames[seconds]['file']
        stem = f'compare_{seconds:07.3f}'
        metrics_file = output / f'{stem}.json'
        montage_file = output / f'{stem}.png'
        with redirect_stdout(io.StringIO()):
            compare(ref_img, cand_img, montage_file, metrics_file,
                    reference_label=f"Reference ({reference_engine})", candidate_label=candidate_engine)
        metrics = json.loads(metrics_file.read_text())
        with Image.open(ref_img) as img:
            metrics['reference_descriptors'] = descriptors(img)
        with Image.open(cand_img) as img:
            metrics['candidate_descriptors'] = descriptors(img)
        metrics['seconds_from_audio_start_requested'] = seconds
        metrics['reference_captured_seconds'] = ref_frames[seconds]['captured_seconds']
        metrics['candidate_captured_seconds'] = cand_frames[seconds]['captured_seconds']
        metrics_file.write_text(json.dumps(metrics, indent=2) + '\n')
        rows.append({'seconds': seconds, 'mae': metrics['mean_absolute_rgb_difference'],
                     'rmse': metrics['rmse_rgb'], 'psnr': metrics['psnr_db'],
                     'luma_ref': metrics['reference_descriptors']['mean_luma'],
                     'luma_vk': metrics['candidate_descriptors']['mean_luma'],
                     'ref_seconds': ref_frames[seconds]['captured_seconds'],
                     'vk_seconds': cand_frames[seconds]['captured_seconds'],
                     'image': montage_file.name, 'metrics': metrics_file.name})
    with (output / 'metrics.csv').open('w', newline='') as file:
        writer = csv.DictWriter(file, fieldnames=rows[0].keys())
        writer.writeheader()
        writer.writerows(rows)
    report = {
        'schema_version': 1,
        'preset': ref_manifest['preset'],
        'preset_sha256': ref_manifest['preset_sha256'],
        'reference_engine': reference_engine,
        'candidate_engine': candidate_engine,
        'audio_sha256': ref_manifest['audio_sha256'],
        'frames': rows,
        'average_mae': round(statistics.mean(r['mae'] for r in rows), 4),
        'average_psnr_db': round(statistics.mean(r['psnr'] for r in rows if r['psnr'] is not None), 4)
                           if any(r['psnr'] is not None for r in rows) else None,
        'interpretation': 'Descriptive only. Independent renderers have unmatched RNG, audio input buffering, '
                          'render frame histories and time origins. Not an absolute fidelity score.',
    }
    (output / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    items = '\n'.join(
        f'<section><h2>Audio +{r["seconds"]:.3f}s; MAE {r["mae"]:.2f}; '
        f'PSNR {r["psnr"] if r["psnr"] is not None else "identical"} dB</h2>'
        f'<a href="{escape(r["image"])}"><img loading="lazy" '
        f'src="{escape(r["image"])}" alt="comparison at {r["seconds"]} seconds"></a>'
        f'<p><a href="{escape(r["metrics"])}">Full metrics</a></p></section>'
        for r in rows)
    (output / 'index.html').write_text('''<!doctype html><html lang="en"><meta charset="utf-8">
<title>MilkDropVK Fidelity Comparison</title><style>
body{font:16px system-ui,sans-serif;background:#141820;color:#eceef1;margin:2rem auto;max-width:1350px;padding:0 1rem}
section{margin:2.5rem 0}img{max-width:100%;height:auto;border-radius:6px}
a{color:#9dccff}.warning{padding:1rem;background:#252a35;border-radius:8px}</style>
<h1>MilkDropVK comparison: ''' + escape(Path(ref_manifest['preset']).name) + '''</h1>
<p class="warning">Metrics describe pixel differences, NOT absolute fidelity: audio capture latency,
wall clock, feedback history, RNG seeds and shader implementations are not yet deterministic.</p>
''' + items + '</html>\n', encoding='utf-8')
    print(f'[compare] {Path(ref_manifest["preset"]).name}: {len(rows)} frames; '
          f'mean MAE {report["average_mae"]:.2f}; {output / "index.html"}')
    return report


def suite_index(root: Path) -> None:
    links = []
    for file in sorted(root.glob('*/comparison/report.json')):
        record = json.loads(file.read_text())
        link = file.parent.relative_to(root) / 'index.html'
        stability = file.parent.parent / 'reference-stability' / 'report.json'
        if stability.exists():
            stable = json.loads(stability.read_text())
            extra = f' &mdash; reference repeat MAE {stable["average_mae"]:.2f}'
        else:
            extra = ''
        links.append(f'<li><a href="{escape(str(link))}">{escape(Path(record["preset"]).name)}</a> '
                     f'(mean MAE {record["average_mae"]:.2f}{extra})</li>')
    (root / 'index.html').write_text('<!doctype html><meta charset="utf-8"><title>MilkDropVK Fidelity Suite</title>'
                                    '<h1>MilkDropVK Fidelity Suite</h1><p>MAE is descriptive, not a calibrated '
                                    'fidelity score. Open a case for side-by-side captures.</p><ul>'
                                    + '\n'.join(links) + '</ul>\n', encoding='utf-8')
    print(f'[compare] suite gallery: {root / "index.html"} ({len(links)} cases)')


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--reference', type=Path)
    p.add_argument('--candidate', type=Path)
    p.add_argument('--output', type=Path)
    p.add_argument('--suite-root', type=Path)
    args = p.parse_args()
    if args.suite_root:
        suite_index(args.suite_root)
    elif args.reference and args.candidate and args.output:
        compare_pair(args.reference, args.candidate, args.output)
    else:
        p.error('specify --suite-root or all of --reference, --candidate and --output')


if __name__ == '__main__':
    main()
