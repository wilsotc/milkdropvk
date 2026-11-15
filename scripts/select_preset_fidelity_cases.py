#!/usr/bin/env python3
"""Select a small, reproducible, feature-stratified visual testing set.

Input: JSON emitted by the *enhanced* preset_audit tool. Pure stdlib.
This is for human review, not a pixel-accurate fidelity benchmark.
"""
import argparse
import json
import shlex
from pathlib import Path


def active(features, category):
    usage = features.get(category + "_usage", {})
    return (usage.get("slots_enabled_static", 0) > 0 or
            usage.get("slots_potentially_dynamic", 0) > 0)


def groups(features):
    wave, shape = active(features, "wave"), active(features, "shape")
    shader = features.get("shader_code", False)
    wave_mode = features.get("nondefault_wave_mode", False)
    if not wave and not shape and not shader and not wave_mode:
        return "baseline"
    if wave_mode and not wave and not shape and not shader:
        return "builtin_wave_modes"
    if wave and not shape and not shader:
        return "custom_waves"
    if shape and not wave and not shader:
        return "custom_shapes"
    if wave and shape and not shader:
        return "combined_geometry"
    if shader and not wave and not shape:
        return "shader_only"
    return "complex_mixed"


def select(report, limit):
    categories = ["baseline", "builtin_wave_modes", "custom_waves",
                  "custom_shapes", "combined_geometry", "shader_only", "complex_mixed"]
    bins = {key: [] for key in categories}
    for preset in report["presets"]:
        if not preset.get("parsed", False):
            continue
        category = groups(preset["features"])
        bins[category].append(preset)
    selected = []
    for category in categories:
        # Prefer GPU candidates where available, then fewer warnings.
        ordered = sorted(bins[category], key=lambda preset:
                         (not preset.get("gpu_warp_candidate", False),
                          len(preset.get("warnings", [])),
                          Path(preset["path"]).name.casefold()))
        for preset in ordered[:limit]:
            selected.append({
                "group": category,
                "path": preset["path"],
                "preset": Path(preset["path"]).name,
                "gpu_warp_candidate": preset.get("gpu_warp_candidate", False),
                "features": preset["features"],
                "warnings": preset.get("warnings", []),
            })
    return {"note": "Selection for manual visual comparison, NOT visual compatibility certification",
            "group_totals": {key: len(bins[key]) for key in categories},
            "selected": selected}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("audit_json", type=Path)
    parser.add_argument("--per-group", type=int, default=2)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.per_group < 1 or args.per_group > 100:
        parser.error("--per-group must be between 1 and 100")
    report = json.loads(args.audit_json.read_text(encoding="utf-8"))
    if report.get("schema_version", 0) < 2:
        parser.error("This selector requires audit schema version 2; rerun preset_audit after applying the patch")
    selected = select(report, args.per_group)
    for group, count in selected["group_totals"].items():
        print(f"[fidelity] {group}: {count} eligible presets")
    for item in selected["selected"]:
        print(f"[fidelity] {item['group']}: {item['preset']}")
        print("  ./build/milkdropvk --preset " + shlex.quote(item["path"]) + " --mesh 64x48 --fps 120")
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(json.dumps(selected, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        print(f"[fidelity] wrote {args.output}")


if __name__ == "__main__":
    main()
