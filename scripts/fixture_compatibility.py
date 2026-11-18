#!/usr/bin/env python3
"""Behavioral .milk compatibility checks against MilkDropVK production CPU code.

This intentionally does NOT compare reference screenshots or use image MAE.
It verifies fixture isolation, parsing/alias mapping, per-frame EEL, CPU
per-pixel warp effects, classic compositing plus border/motion-vector geometry and native
mode-0/1/2/3/4/5/6/7 silent waveform geometry. Vulkan/output
features are reported as NOT_VERIFIED or KNOWN_UNSUPPORTED, never as passed.
"""
from __future__ import annotations

import argparse
import json
import math
import subprocess
import sys
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PAIR_FIELDS = {
    'shader_warp_decay': 'warp_3',
    'shader_comp_tint': 'comp_3',
    'shader_sampler_wrap_filter': 'comp_3',
    'shader_sampler_clamp_filter': 'comp_3',
    'shader_sampler_point_address': 'comp_3',
    'shader_branch_uv': 'comp_3',
    'shader_ternary_uv': 'comp_3',
    'shader_noise_toggle': 'comp_3',
    'shader_noise_animation': 'comp_3',
    'shader_noise_resolution': 'comp_3',
    'shader_noisevol_toggle': 'comp_3',
    'shader_noisevol_animation': 'comp_3',
    'shader_noisevol_resolution': 'comp_3',
    'shader_noisevol_warp_toggle': 'warp_3',
    'shader_blur_composite_toggle': 'comp_3',
    'shader_blur_strength_1_3': 'comp_2',
    'shader_blur_warp_toggle': 'warp_2',
    'shader_blur_range1_max': 'b1x',
    'shader_blur_edge_darkening': 'b1ed',
    'shader_blur_range3_min': 'b3n',
    'shader_blur_nested_parent': 'b1x',
    'shader_blur_nested_child': 'b2n',
    'shader_blur_stage9_comp_packed_range': 'b1x',
    'shader_blur_stage9_comp_edge_propagation': 'b1ed',
    'shader_blur_stage9_warp_edge_propagation': 'b1ed',
    'shader_q1_comp_toggle': 'per_frame_1',
    'shader_q32_warp_toggle': 'per_frame_1',
    'shader_component_red': 'comp_3',
    'shader_component_rgb': 'comp_3',
    'shader_uv_write': 'warp_2',
    'shader_warp_component_red': 'warp_3',
    'shader_warp_component_rgb': 'warp_3',
    'shader_comp_q32_present': 'per_frame_1',
    'shader_comp_uv_present': 'comp_2',
    'wave_mode_0_to_7': 'nWaveMode',
    'wave_dots': 'bWaveDots',
    'wave_additive': 'bAdditiveWaves',
    'wave_scale': 'fWaveScale',
    'decay': 'fDecay',
    'zoom': 'zoom',
    'rotation': 'rot',
    'texwrap': 'bTexWrap',
    'per_frame_motion': 'per_frame_1',
    'per_pixel_radial': 'per_pixel_1',
    'gamma': 'fGammaAdj',
    'classic_hue': 'fShader',
    'invert': 'bInvert',
    'brighten': 'bBrighten',
    'darken': 'bDarken',
    'solarize': 'bSolarize',
    'echo_alpha': 'fVideoEchoAlpha',
    'echo_zoom': 'fVideoEchoZoom',
    'echo_orient_0_1': 'nVideoEchoOrientation',
    'echo_orient_2_3': 'nVideoEchoOrientation',
    'outer_border_alpha': 'ob_a',
    'inner_border_alpha': 'ib_a',
    'motion_alpha': 'mv_a',
    'motion_length': 'mv_l',
    'motion_offset_x': 'mv_dx',
    'custom_shape_enabled': 'shapecode_0_enabled',
    'custom_shape_border_alpha': 'shapecode_0_border_a',
    'shape_texture': 'shapecode_0_textured',
    'shape_additive': 'shapecode_0_additive',
    'shape_instances': 'shapecode_0_num_inst',
    'custom_wave_enable': 'wavecode_0_enabled',
    'custom_wave_samples': 'wavecode_0_samples',
    'custom_wave_dots': 'wavecode_0_bUseDots',
    'custom_wave_thick': 'wavecode_0_bDrawThick',
    'custom_wave_color_wrap': 'wave_0_per_point2',
    'custom_wave_additive': 'wavecode_0_bAdditive',
    'custom_wave_spectrum': 'wavecode_0_bSpectrum',
    'custom_wave_audio_pcm_sep': 'wavecode_0_sep',
    'custom_wave_audio_smoothing': 'wavecode_0_smoothing',
    'custom_wave_audio_spectrum_span': 'wavecode_0_sep',
    'custom_wave_audio_scale': 'wavecode_0_scaling',
}


def fixture_fields(path: Path) -> dict[str, str]:
    """Parse simple one-key-per-line fixtures, not the full MilkDrop grammar."""
    result: dict[str, str] = {}
    in_section = False
    for raw in path.read_text(encoding='utf-8-sig').splitlines():
        line = raw.strip()
        if not line or line.startswith(';') or line.startswith('//'):
            continue
        if line.startswith('['):
            in_section = line.lower() == '[preset00]'
            continue
        if in_section and '=' in line:
            key, value = line.split('=', 1)
            key = key.strip()
            if key in result:
                raise ValueError(f'{path}: duplicated {key!r} (fixtures must remain simple)')
            result[key] = value.strip()
    if not result:
        raise ValueError(f'{path}: empty or missing [preset00]')
    return result


def validate_pairs(entries: list[dict], paths: dict[str, Path]) -> list[str]:
    issues: list[str] = []
    groups: dict[str, list[dict]] = defaultdict(list)
    for entry in entries:
        if pair := entry.get('pair'):
            groups[pair].append(entry)
    for pair, cases in sorted(groups.items()):
        if pair not in PAIR_FIELDS:
            issues.append(f'{pair}: missing explicit pair field specification')
            continue
        key = PAIR_FIELDS[pair]
        fields = [fixture_fields(paths[c['path']]) for c in cases]
        if len(fields) != (8 if pair == 'wave_mode_0_to_7' else 2):
            issues.append(f'{pair}: wrong number of fixtures ({len(fields)})')
            continue
        if not all(key in f for f in fields):
            issues.append(f'{pair}: test parameter {key!r} absent')
            continue
        keys = set().union(*(f.keys() for f in fields))
        varying = {k for k in keys if len({f.get(k) for f in fields}) > 1}
        if varying != {key}:
            issues.append(f'{pair}: expected only {key} to vary; observed {sorted(varying)}')
        if len({f[key] for f in fields}) != len(fields):
            issues.append(f'{pair}: test values for {key} are not unique')
    return issues


def approximately(actual: object, expected: object, *, atol: float = 2e-4) -> bool:
    if isinstance(expected, bool):
        return type(actual) is bool and actual == expected
    if isinstance(expected, (float, int)):
        return (isinstance(actual, (float, int)) and not isinstance(actual, bool)
                and math.isfinite(actual) and abs(float(actual) - float(expected)) <= atol)
    return actual == expected


def check_fields(label: str, actual: dict, expected: dict) -> list[str]:
    failures: list[str] = []
    for key, value in expected.items():
        if key not in actual:
            failures.append(f'{label}.{key}: probe did not supply the field')
        elif isinstance(value, dict) and set(value).issubset({'min', 'max'}) and value:
            number = actual[key]
            if (not isinstance(number, (int, float)) or not math.isfinite(number)
                    or ('min' in value and number < value['min'])
                    or ('max' in value and number > value['max'])):
                failures.append(f'{label}.{key}: expected interval {value}, got {number}')
        elif not approximately(actual[key], value):
            failures.append(f'{label}.{key}: expected {value!r}, got {actual[key]!r}')
    return failures


def run_probe(executable: Path, preset: Path, time: float,
              signal: str | None = None) -> dict:
    command = [str(executable), str(preset), f'{time:.17g}']
    if signal is not None:
        command.append(signal)
    result = subprocess.run(command,
                            text=True, capture_output=True, check=False, timeout=20)
    if result.returncode:
        raise RuntimeError(f'probe failed for {preset.name} at t={time}: '
                           f'{result.stderr.strip() or result.stdout.strip()}')
    return json.loads(result.stdout)


def analyze(manifest: Path, probe: Path) -> dict:
    data = json.loads(manifest.read_text())
    entries = data['selected']
    if data.get('semantic_schema_version') != 1:
        raise ValueError('manifest needs semantic_schema_version=1')
    paths: dict[str, Path] = {}
    failures: list[str] = []
    for c in entries:
        name = c['path']
        if name in paths:
            failures.append(f'duplicate fixture path: {name}')
        path = (ROOT / name).resolve()
        if not path.is_relative_to((ROOT / 'tests/fixtures/milkdrop').resolve()):
            failures.append(f'fixture outside repository fixture directory: {name}')
        if not path.is_file():
            failures.append(f'missing fixture: {name}')
        paths[name] = path
    if failures:
        return {'summary': {'total': len(entries), 'failed': len(failures)}, 'failures': failures}
    failures += validate_pairs(entries, paths)
    results = []
    for c in entries:
        name = c['path']
        spec = c['semantic_expectations']
        issues = []
        try:
            frame_specs = spec.get('frames', [{'time': 0.0}])
            for frame_spec in frame_specs:
                time = frame_spec['time']
                state = run_probe(probe, paths[name], time, spec.get('probe_signal'))
                if 'feedback' in spec:
                    issues += check_fields(f'{name}@{time}.feedback', state['feedback'], spec['feedback'])
                if 'feedback' in frame_spec:
                    issues += check_fields(f'{name}@{time}.feedback', state['feedback'], frame_spec['feedback'])
                if 'probe' in frame_spec:
                    issues += check_fields(f'{name}@{time}.probe', state, frame_spec['probe'])
                if 'probe' in spec:
                    issues += check_fields(f'{name}@{time}.probe', state, spec['probe'])
                if 'waveform' in spec:
                    issues += check_fields(f'{name}@{time}.waveform', state, spec['waveform'])
        except (RuntimeError, OSError, ValueError, KeyError) as exc:
            issues.append(f'{name}: {exc}')
        failures += issues
        results.append({
            'preset': name,
            'cpu_semantics': 'FAIL' if issues else 'PASS',
            'rendering': c['rendering_status'].upper(),
            'rendering_gap': c.get('rendering_gap'),
            'failures': issues,
        })
    statuses = Counter(r['rendering'] for r in results)
    return {
        'schema_version': 1,
        'basis': 'Production PresetScript + CPU warp mesh / waveform geometry; no GPU reference image claims',
        'summary': {'total': len(entries), 'cpu_passed': sum(not r['failures'] for r in results),
                    'failed': len(failures), 'rendering_statuses': dict(statuses),
                    'pair_groups_checked': len({c['pair'] for c in entries if c.get('pair')})},
        'failures': failures,
        'cases': results,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cases', type=Path,
                        default=ROOT / 'tests/fixtures/milkdrop/cases.json')
    parser.add_argument('--probe', type=Path, required=True,
                        help='Compiled build/fixture_probe executable')
    parser.add_argument('--output', type=Path, help='Optional JSON report path (under ignored reports/)')
    parser.add_argument('--quiet', action='store_true')
    args = parser.parse_args(argv)
    report = analyze(args.cases.resolve(), args.probe.resolve())
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(json.dumps(report, indent=2) + '\n')
    # Quiet mode suppresses successful runs, never the reason for a failure.
    if not args.quiet or report['summary']['failed']:
        s = report['summary']
        print(f'[functional] {s.get("cpu_passed", 0)}/{s["total"]} CPU fixture checks passed; '
              f'{s["failed"]} failures')
        print(f'[functional] Rendering status (NOT pixel-fidelity scores): '
              f'{s.get("rendering_statuses", {})}')
        for message in report['failures']:
            print(f'  FAIL {message}')
        if args.output:
            print(f'[functional] JSON report: {args.output}')
    return 1 if report['summary']['failed'] else 0


if __name__ == '__main__':
    sys.exit(main())
