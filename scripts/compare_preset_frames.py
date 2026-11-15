#!/usr/bin/env python3
"""Side-by-side inspection of *already captured* MilkDrop3 and MilkDropVK frames.

No time/audio synchronization is performed. Numeric differences are descriptive,
not a fidelity score, unless source images have deterministic, aligned inputs.
"""
import argparse
import json
import math
from pathlib import Path


def compare(reference_path: Path, candidate_path: Path, output_path: Path, metrics_path: Path, reference_label: str = "Reference (MilkDrop3)", candidate_label: str = "MilkDropVK"):
    try:
        from PIL import Image, ImageChops, ImageDraw, ImageEnhance, ImageStat
    except ImportError as exc:
        raise SystemExit("Pillow is required: sudo pacman -S python-pillow") from exc

    with Image.open(reference_path) as image:
        reference = image.convert("RGB")
    with Image.open(candidate_path) as image:
        candidate = image.convert("RGB")
    if reference.size != candidate.size:
        raise SystemExit(
            f"Image dimensions differ: reference={reference.size}, candidate={candidate.size}. "
            "Crop to equal content areas first; automatic scaling would invalidate comparison."
        )

    diff = ImageChops.difference(reference, candidate)
    stat = ImageStat.Stat(diff)
    mae = sum(stat.mean) / 3.0
    rmse = math.sqrt(sum(v * v for v in stat.rms) / 3.0)
    psnr = float("inf") if rmse == 0 else 20 * math.log10(255.0 / rmse)
    brightness_ref = sum(ImageStat.Stat(reference).mean) / 3.0
    brightness_candidate = sum(ImageStat.Stat(candidate).mean) / 3.0
    black_limit = 8
    # Fast histogram-based approximation: pixels for which *all* RGB components
    # are <= black_limit. Avoid treating saturated colors as dark background.
    def pixel_stream(img):
        return img.get_flattened_data() if hasattr(img, "get_flattened_data") else img.getdata()
    black_ref = sum(1 for pixel in pixel_stream(reference) if max(pixel) <= black_limit)
    black_candidate = sum(1 for pixel in pixel_stream(candidate) if max(pixel) <= black_limit)
    pixels = reference.width * reference.height

    margin, label_height = 12, 30
    w, h = reference.size
    montage = Image.new("RGB", (w * 3 + margin * 4, h + label_height + margin * 2), (24, 24, 28))
    contrast_diff = ImageEnhance.Brightness(diff).enhance(4.0)
    for i, (label, frame) in enumerate((
        (reference_label, reference),
        (candidate_label, candidate),
        ("Absolute pixel difference x4", contrast_diff),
    )):
        x = margin + i * (w + margin)
        montage.paste(frame, (x, margin + label_height))
        ImageDraw.Draw(montage).text((x, margin), label, fill="white")
    output_path.parent.mkdir(parents=True, exist_ok=True)
    montage.save(output_path)

    result = {
        "reference": str(reference_path),
        "candidate": str(candidate_path),
        "dimensions": [w, h],
        "mean_absolute_rgb_difference": round(mae, 4),
        "rmse_rgb": round(rmse, 4),
        "psnr_db": None if math.isinf(psnr) else round(psnr, 4),
        "mean_brightness_reference": round(brightness_ref, 4),
        "mean_brightness_candidate": round(brightness_candidate, 4),
        "near_black_fraction_reference": round(black_ref / pixels, 6),
        "near_black_fraction_candidate": round(black_candidate / pixels, 6),
        "comparison_validity": "descriptive only unless identical audio, elapsed time, RNG seed, viewport, and frame history",
    }
    metrics_path.parent.mkdir(parents=True, exist_ok=True)
    metrics_path.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(result, indent=2))
    print(f"Montage saved: {output_path}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path, help="Cropped MilkDrop3/reference image")
    parser.add_argument("candidate", type=Path, help="Cropped MilkDropVK image of the same dimensions")
    parser.add_argument("--out", type=Path, default=Path("reports/visual-montage.png"))
    parser.add_argument("--metrics", type=Path, default=Path("reports/visual-metrics.json"))
    args = parser.parse_args()
    compare(args.reference, args.candidate, args.out, args.metrics)


if __name__ == "__main__":
    main()
