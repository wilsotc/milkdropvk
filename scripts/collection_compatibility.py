#!/usr/bin/env python3
"""Inventory, compile and run each MilkDrop preset in an isolated process on Venus."""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import csv
import json
import math
import os
from pathlib import Path
import re
import resource
import shutil
import subprocess
import tempfile
import time

from fidelity_capture import capture_runtime, digest, headless_wayland, require_tools, verify_venus_capture
from runtime_preset_audit import ROOT, run_preset
from spirv_preset_audit import VARIANTS, compile_variant

SHADER_KEY = re.compile(r'^(warp|comp)_\d+\s*=', re.I)
EQUATION_KEY = re.compile(r'^(per_(?:frame|pixel|vertex)|(?:wave|shape)_\d+_per_)', re.I)
TOKENS = {
    'audio_expressions': r'\b(?:bass|mid|treb|vol)(?:_att)?\b',
    'random_expressions': r'\b(?:rand\s*\(|rand_(?:frame|preset))',
    'q_registers': r'\bq(?:[1-9]|[12]\d|3[0-2])\b',
    'feedback_sampling': r'\b(?:GetPixel|sampler_(?:[fp][cw]_)?main)\b',
    'external_random_texture': r'\bsampler_(?:[fp][cw]_)?rand\d+\b',
    'blur': r'\b(?:GetBlur[123]|sampler_blur[123])\b',
    'time_expressions': r'\b(?:time|frame|fps|progress)\b',
    'math_domain_risk': r'(?<!/)/(?!/)|\b(?:sqrt|log|log10|pow|normalize|clamp)\s*\(',
}
VALIDATION_ERROR = re.compile(r'^.*(?:Validation Error|\bERROR\s*:\s*(?:\[|VUID)).*$', re.M)
VALIDATION_LAYER = 'Insert instance layer "VK_LAYER_KHRONOS_validation"'
PROBE = re.compile(r'^\[present-probe\] captured frame=(\d+) size=(\d+x\d+) .*nonblack=(\d+)/(\d+) FNV64=(\S+)', re.M)


def source_features(path):
    text = path.read_bytes().decode('latin-1')
    code, authored = [], set()
    vertex_power = False
    for raw in text.splitlines():
        line = raw.split('//', 1)[0].strip()
        match = SHADER_KEY.match(line)
        if match and line[match.end():].strip('` \t'):
            authored.add('warp' if match[1].lower() == 'warp' else 'composite')
        if match or EQUATION_KEY.match(line):
            expression = line.partition('=')[2]
            code.append(expression)
            if line.lower().startswith(('per_pixel_', 'per_vertex_')):
                vertex_power |= bool(re.search(r'\^|\bpow\s*\(', expression, re.I))
    source = '\n'.join(code)
    features = {key: bool(re.search(pattern, source, re.I)) for key, pattern in TOKENS.items()}
    features['feedback_parameters'] = bool(re.search(r'^\s*(?:fdecay|btexwrap|fvideoechoalpha)\s*=', text, re.I | re.M))
    features['per_vertex_power'] = vertex_power
    return features, sorted(authored)


def run_offline(path, args):
    features, authored = source_features(path)
    record = {'path': str(path), 'sha256': digest(path), 'source_features': features, 'authored': authored,
              'stages': {}, 'offline': {'status': 'launch_failed'}}
    with tempfile.TemporaryDirectory(prefix='milkdropvk-compile-') as work:
        dump = Path(work) / 'glsl'
        output = Path(work) / 'cpu.json'
        try:
            proc = subprocess.run([str(args.audit), '--json', str(output), '--dump-shaders', str(dump), str(path)],
                                  capture_output=True, text=True, errors='replace', timeout=args.timeout)
        except subprocess.TimeoutExpired:
            record['offline']['status'] = 'timeout'
            return record
        except OSError as exc:
            record['offline']['diagnostic'] = str(exc)
            return record
        record['offline'] = {'returncode': proc.returncode, 'diagnostic': proc.stderr.strip()}
        if proc.returncode != 0:
            record['offline']['status'] = 'crash' if proc.returncode < 0 else 'failed'
            return record
        parsed = json.loads(output.read_text())['presets'][0]
        record['offline']['status'] = parsed['status']
        record['inventory'] = {key: parsed[key] for key in ('features', 'warnings', 'parse_error', 'parsed', 'gpu_warp_candidate')}
        for stage, variants in VARIANTS.items():
            if not parsed['features'][stage + '_shader_code']:
                continue
            prefix = 'comp' if stage == 'composite' else stage
            entry = {'status': 'not_translated', 'diagnostics': [
                warning for warning in parsed['warnings'] if warning.startswith(prefix + ' shader unsupported:')]}
            record['stages'][stage] = entry
            if parsed[stage + '_translated']:
                entry['variants'] = {variant: compile_variant(dump / f'0_{variant}.frag', args.glslc, ROOT / 'shaders', args.timeout)
                                     for variant in variants}
                entry['status'] = 'compiled' if all(v['status'] == 'compiled' for v in entry['variants'].values()) else 'compile_failed'
        if parsed['parsed']:
            record['authored'] = sorted(record['stages'])
    return record


def runtime_result(record, result, log, frames, require_validation=False):
    log_lines = log.splitlines()
    valid_frames = False
    result['validation_errors'] = sorted(set(VALIDATION_ERROR.findall(log)))
    result['validation_active'] = VALIDATION_LAYER in log
    codes = re.findall(r'\b(?:VUID|UNASSIGNED)-[\w-]+', '\n'.join(result['validation_errors']))
    result['validation_ids'] = sorted(set(codes))
    if result['status'] not in ('timeout', 'launch_failed'):
        code = result['returncode']
        if code < 0:
            result['status'] = 'crash'
        elif '[preset] loaded ' not in log and not (record.get('inventory') or {}).get('parsed'):
            result['status'] = 'unsupported_format' if record['offline']['status'] == 'unsupported_format' else 'parse_failed'
        else:
            try:
                result['selected'] = verify_venus_capture(log, frames)
                valid_frames = code == 0 and '[preset] loaded ' in log
                if require_validation and not result['validation_active']:
                    valid_frames = False
                    result['issues'].append('validation layer not inserted')
            except RuntimeError as exc:
                result['issues'].append(str(exc))
            result['status'] = 'runtime_successful' if valid_frames else 'render_failed'
    result['completed'] = valid_frames
    probe = PROBE.search(log)
    if probe:
        result['capture'] = dict(zip(('frame', 'size', 'nonblack', 'pixels', 'fnv64'), probe.groups()))
    stages = result.get('frames', [])
    result['all_authored_active'] = valid_frames and all(
        all(row[stage] == (stage in record['authored']) for stage in VARIANTS) for row in stages)
    result['compute_blur'] = any(line.startswith(('[blur] warp feedback pyramid active',
                                                  '[blur] composite feedback pyramid active')) for line in log_lines)
    return result


def classifications(row):
    runtime = row['runtime']
    labels = [runtime['status']]
    if row.get('inventory', {}).get('parsed'):
        labels.append('parsed')
    if any(stage['status'] != 'compiled' for stage in row['stages'].values()):
        labels.append('translation_failure')
    elif row['stages']:
        labels.append('translated')
    warnings = row.get('inventory', {}).get('warnings', [])
    if (runtime.get('texture_failures') or row['offline']['status'] == 'unsupported_format' or
            any('unsupported' in warning for warning in warnings)):
        labels.append('unsupported_feature')
    if any(warning.startswith('GPU per-pixel EEL unavailable:') for warning in warnings):
        labels.append('cpu_eel_fallback')
    if runtime.get('capture', {}).get('nonblack') == '0':
        labels.append('visually_suspect')
    return labels


def write_reports(out, metadata, records):
    for row in records:
        row['classification'] = classifications(row)
    feature_counts = Counter(feature for row in records for feature, value in row['source_features'].items() if value)
    feature_counts.update(feature for row in records for feature, value in row.get('inventory', {}).get(
        'features', {}).items() if value is True)
    summary = {
        'total': len(records), 'features': dict(feature_counts),
        'offline': dict(Counter(row['offline']['status'] for row in records)),
        'runtime': dict(Counter(row['runtime']['status'] for row in records)),
        'stages': dict(Counter(f"{stage}:{item['status']}" for row in records for stage, item in row['stages'].items())),
        'all_authored_active': sum(row['runtime']['all_authored_active'] for row in records),
        'shader_presets_all_authored_active': sum(bool(row['authored']) and row['runtime']['all_authored_active'] for row in records),
        'validation_affected': sum(bool(row['runtime']['validation_errors']) for row in records),
        'validation_active': sum(row['runtime'].get('validation_active', False) for row in records),
        'validation_ids': dict(Counter(code for row in records for code in row['runtime']['validation_ids'])),
        'blur_active': sum(row['runtime']['compute_blur'] for row in records),
        'black_samples': sum(row['runtime'].get('capture', {}).get('nonblack') == '0' for row in records),
        'classification': dict(Counter(label for row in records for label in row['classification'])),
    }
    tmp = out / 'audit.json.tmp'
    tmp.write_text(json.dumps({**metadata, 'summary': summary, 'presets': records}, ensure_ascii=False, indent=2) + '\n')
    tmp.replace(out / 'audit.json')
    with (out / 'audit.csv').open('w', newline='') as stream:
        writer = csv.writer(stream)
        writer.writerow(('preset', 'sha256', 'offline', 'runtime', 'exit', 'warp', 'composite', 'all_authored_active',
                         'compute_blur', 'nonblack', 'validation_active', 'validation_ids', 'classification',
                         'issues', 'features', 'log'))
        for row in records:
            runtime = row['runtime']
            writer.writerow((Path(row['path']).name, row['sha256'], row['offline']['status'], runtime['status'],
                             runtime.get('returncode'), row['stages'].get('warp', {}).get('status', ''),
                             row['stages'].get('composite', {}).get('status', ''), runtime['all_authored_active'],
                             runtime['compute_blur'], runtime.get('capture', {}).get('nonblack'),
                             runtime.get('validation_active'), ' | '.join(runtime['validation_ids']),
                             ' | '.join(row['classification']), ' | '.join(runtime['issues']),
                             ' | '.join(sorted({feature for feature, value in row['source_features'].items() if value} |
                                               {feature for feature, value in row.get('inventory', {}).get('features', {}).items()
                                                if value is True})), runtime['log']))
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('collection', type=Path)
    parser.add_argument('--build', type=Path, default=ROOT / 'build-aipc')
    parser.add_argument('--renderer', type=Path)
    parser.add_argument('--audit', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--audio', type=Path, required=True)
    parser.add_argument('--frames', type=int, default=8)
    parser.add_argument('--fps', type=int, default=60)
    parser.add_argument('--timeout', type=float, default=20)
    parser.add_argument('--texture-dir', type=Path)
    parser.add_argument('--limit', type=int)
    parser.add_argument('--match', help='Match filenames with a regular expression')
    parser.add_argument('--paths-from', type=Path, help='Audit an exact list of paths relative to the collection')
    parser.add_argument('--force-cpu-mesh', action='store_true', help='Evaluate per-vertex EEL on the CPU; render on Venus')
    parser.add_argument('--glslc', default='glslc')
    parser.add_argument('--validation', action='store_true')
    parser.add_argument('--keep-frames', help='Keep full framebuffer PPMs for filenames matching this regular expression')
    args = parser.parse_args()
    if not (1 <= args.frames <= 10000 and 1 <= args.fps <= 360 and math.isfinite(args.timeout) and args.timeout > 0
            and (args.limit is None or args.limit > 0)):
        parser.error('Require valid frames, fps and positive timeout')
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    require_tools('gnome-shell', 'dbus-run-session', 'vulkaninfo', args.glslc, x11=False)
    root = args.collection.resolve(strict=True)
    files = {path for path in root.rglob('*') if path.is_file() and path.suffix.lower() in ('.milk', '.milk2')}
    if args.paths_from:
        requested = {root / name for name in args.paths_from.read_text().splitlines() if name}
        if not requested <= files:
            parser.error('--paths-from lists missing paths or paths outside the collection')
        files = requested
    files = sorted(path for path in files if not args.match or re.search(args.match, path.name, re.I))[:args.limit]
    if not files:
        parser.error('No presets selected')
    out = args.output.resolve()
    args.audit = (args.audit or args.build / 'preset_audit').resolve(strict=True)
    binary = (args.renderer or args.build / 'milkdropvk').resolve(strict=True)
    audio = args.audio.resolve(strict=True)
    out.mkdir(parents=True)
    (out / 'logs').mkdir()
    if args.keep_frames:
        (out / 'frames').mkdir()

    env = {key: value for key, value in os.environ.items() if not key.startswith(('MILKDROPVK_', 'VK_'))
           or key in ('VK_LAYER_PATH', 'VK_ADD_LAYER_PATH', 'VK_LOADER_DEBUG')}
    env.update(SDL_VIDEODRIVER='wayland', SDL_AUDIODRIVER='dummy',
               VK_DRIVER_FILES='/usr/share/vulkan/icd.d/virtio_icd.json')
    if args.validation:
        env['VK_INSTANCE_LAYERS'] = 'VK_LAYER_KHRONOS_validation'
        env['VK_LOADER_DEBUG'] = 'layer'
    if args.texture_dir:
        env['MILKDROPVK_TEXTURE_DIR'] = str(args.texture_dir.resolve(strict=True))
    if args.force_cpu_mesh:
        env['MILKDROPVK_FORCE_CPU_MESH'] = '1'
    metadata = {'schema_version': 1, 'collection': str(root), 'frames': args.frames, 'fps': args.fps,
                'timeout': args.timeout, 'validation_requested': args.validation, 'force_cpu_mesh': args.force_cpu_mesh,
                'texture_dir': env.get('MILKDROPVK_TEXTURE_DIR'), 'icd': env['VK_DRIVER_FILES'],
                'audio': str(audio), 'audio_sha256': digest(audio), 'renderer': str(binary),
                'renderer_sha256': digest(binary), 'audit_binary': str(args.audit), 'audit_sha256': digest(args.audit)}
    started = time.monotonic()
    records = []
    with capture_runtime() as tmp, headless_wayland(env, tmp, out / 'compositor.log'):
        info = subprocess.run(['vulkaninfo', '--summary'], env=env, capture_output=True, text=True, timeout=args.timeout)
        preflight = info.stdout + info.stderr
        (out / 'vulkaninfo.log').write_text(preflight)
        if (info.returncode or 'DRIVER_ID_MESA_VENUS' not in preflight or 'DRIVER_ID_MESA_LLVMPIPE' in preflight
                or (args.validation and VALIDATION_LAYER not in preflight)):
            raise RuntimeError('Venus/validation preflight failed; inspect vulkaninfo.log')
        readback = Path(tmp) / 'frame.ppm'
        env.update(MILKDROPVK_PRESENT_CAPTURE='1', MILKDROPVK_PRESENT_CAPTURE_FRAME=str(args.frames),
                   MILKDROPVK_PRESENT_CAPTURE_PATH=str(readback))
        with ThreadPoolExecutor(max_workers=4) as workers:
            for i, record in enumerate(workers.map(lambda path: run_offline(path, args), files), 1):
                log = out / 'logs' / f'{i:04d}.log'
                readback.unlink(missing_ok=True)
                result = run_preset(binary, Path(record['path']), record['authored'], args.frames,
                                    args.timeout, log, env, fps=args.fps, audio=audio)
                runtime = runtime_result(record, result, log.read_text(errors='replace'), args.frames, args.validation)
                runtime['log'] = f'logs/{log.name}'
                if runtime['completed'] and not readback.is_file():
                    runtime.update(status='render_failed', completed=False, all_authored_active=False)
                    runtime['issues'].append('framebuffer readback file missing')
                if runtime['completed'] and args.keep_frames and re.search(args.keep_frames, Path(record['path']).name, re.I):
                    name = f'frames/{i:04d}.ppm'
                    shutil.copyfile(readback, out / name)
                    runtime['capture']['file'] = name
                record['runtime'] = runtime
                records.append(record)
                if i % 25 == 0 or i == len(files):
                    print(f'{i}/{len(files)} {write_reports(out, metadata, records)["runtime"]}', flush=True)
    metadata['duration_seconds'] = round(time.monotonic() - started, 2)
    print(json.dumps(write_reports(out, metadata, records), indent=2))


if __name__ == '__main__':
    main()
