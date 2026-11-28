#!/usr/bin/env python3
"""Sequential Vulkan runtime smoke audit using an existing SPIR-V audit report.

Requires a working graphical session. Checks submitted/presented/completed frames
and actual selected shader stages, not pixels or reference-renderer equivalence.
"""
import argparse
from collections import Counter
import json
import math
import os
from pathlib import Path
import re
import signal
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
TEXTURE_FAILURE = re.compile(r'^\[texture\] (\S+) missing or unsupported; using classic (warp|composite)$', re.M)
FRAME = re.compile(r'^\[runtime-audit\] frame=(\d+) completed=([01]) warp=([01]) composite=([01]) mesh=(none|gpu|cpu|fullscreen)$', re.M)


def classify(log, returncode, expected, frames):
    rows = [{'index': int(i), 'completed': c == '1', 'warp': w == '1',
             'composite': p == '1', 'mesh': m} for i,c,w,p,m in FRAME.findall(log)]
    issues = []
    if returncode != 0:
        issues.append(f'renderer exit {returncode}')
    if '[preset] loaded ' not in log:
        issues.append('preset load not confirmed')
    if (f'[runtime-audit] complete frames={frames}' not in log.splitlines() or
            [r['index'] for r in rows] != list(range(frames))):
        issues.append('incomplete frame sequence')
    if any(not r['completed'] for r in rows):
        issues.append('frame submission/presentation/completion failed')
    for stage in ('warp', 'composite'):
        if rows and any(r[stage] != (stage in expected) for r in rows):
            issues.append(f'{stage}: actual pipeline differs from authored stage')
    # Loader errors are recorded separately from geometry limitations: a classic
    # preset may render successfully while still carrying unsupported metadata.
    diagnostic = [line for line in log.splitlines()
                  if line.startswith(('[shader]', '[texture]', '[mesh]', '[preset] limitation:', '[preset] failed'))]
    return {'status': 'failed' if issues else 'passed', 'issues': issues,
            'frames': rows, 'diagnostics': diagnostic, 'returncode': returncode,
            'texture_failures': [{'sampler': name, 'stage': stage}
                                 for name, stage in TEXTURE_FAILURE.findall(log)]}


def run_preset(binary, path, expected, frames, timeout, log_path, env, *, fps=60, audio=None):
    started = time.monotonic()
    command = [str(binary), '--preset', str(path), '--fps', str(fps), '--audit-frames', str(frames)]
    if audio is not None:
        command.extend(('--audit-audio', str(audio)))
    with log_path.open('wb') as stream:
        try:
            with subprocess.Popen(command, cwd=ROOT, env=env, stdout=stream,
                                  stderr=subprocess.STDOUT, start_new_session=True) as proc:
                try:
                    rc = proc.wait(timeout=timeout)
                except subprocess.TimeoutExpired:
                    try:
                        os.killpg(proc.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                    rc = proc.wait()
                    return {'status': 'timeout', 'issues': [f'exceeded {timeout:g}s'],
                            'returncode': rc,
                            'seconds': round(time.monotonic()-started, 3)}
                except BaseException:
                    try:
                        os.killpg(proc.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                    proc.wait()
                    raise
        except OSError as exc:
            return {'status': 'launch_failed', 'issues': [str(exc)]}
    result = classify(log_path.read_text(errors='replace'), rc, expected, frames)
    result['seconds'] = round(time.monotonic()-started, 3)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--spirv-report', type=Path, required=True)
    parser.add_argument('--renderer', type=Path, default=ROOT/'build/milkdropvk')
    parser.add_argument('--json', type=Path, required=True)
    parser.add_argument('--logs', type=Path, required=True, help='New directory for per-preset logs')
    parser.add_argument('--frames', type=int, default=8)
    parser.add_argument('--timeout', type=float, default=60)
    parser.add_argument('--shader-only', action='store_true')
    parser.add_argument('--limit', type=int, help='Only test the first N selected presets')
    parser.add_argument('--texture-dir', type=Path)
    parser.add_argument('--retry-report', type=Path,
                        help='Retest only non-passing, parsed presets in a previous runtime report')
    parser.add_argument('--force-cpu-mesh', action='store_true')
    parser.add_argument('--hdr', action='store_true')
    args = parser.parse_args()
    binary = args.renderer.resolve()
    if (not binary.is_file() or not os.access(binary, os.X_OK) or not 1 <= args.frames <= 10000
            or not math.isfinite(args.timeout) or args.timeout <= 0 or (args.limit is not None and args.limit < 1)):
        parser.error('Require executable renderer, frames 1..10000, positive finite timeout and limit')
    if args.json.resolve() == args.spirv_report.resolve() or (args.retry_report and args.json.resolve() == args.retry_report.resolve()):
        parser.error('--json must not overwrite an input report')
    if args.logs.exists():
        parser.error('--logs must name a new directory')
    data = json.loads(args.spirv_report.read_text())
    if data.get('schema_version') != 1 or not isinstance(data.get('presets'), list):
        parser.error('Expected schema version 1 SPIR-V audit JSON')
    retry_paths = None
    if args.retry_report:
        previous = json.loads(args.retry_report.read_text())
        if previous.get('schema_version') != 1 or 'frames_requested' not in previous or not isinstance(previous.get('presets'), list):
            parser.error('Expected schema version 1 runtime audit JSON for --retry-report')
        retry_paths = {r['path'] for r in previous['presets']
                       if r['status'] not in ('passed', 'not_parsed')}
        parsed_paths = {r['path'] for r in data['presets'] if r['parsed']}
        if not retry_paths <= parsed_paths:
            parser.error('Retry paths are absent or unparsed in the SPIR-V report')
        if not retry_paths:
            parser.error('No failed parsed presets to retry')
    if args.texture_dir and not args.texture_dir.is_dir():
        parser.error('--texture-dir must be an existing directory')
    args.logs.mkdir(parents=True)
    args.json.parent.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    # Isolate the smoke run from diagnostic capture and performance settings.
    for key in list(env):
        if key.startswith(('MILKDROPVK_PRESENT_CAPTURE', 'MILKDROPVK_BLUR_CAPTURE')) or key in (
                'MILKDROPVK_HDR', 'MILKDROPVK_FORCE_CPU_MESH', 'MILKDROPVK_PERF'):
            env.pop(key)
    if args.texture_dir:
        env['MILKDROPVK_TEXTURE_DIR'] = str(args.texture_dir.resolve())
    if args.force_cpu_mesh:
        env['MILKDROPVK_FORCE_CPU_MESH'] = '1'
    if args.hdr:
        env['MILKDROPVK_HDR'] = '1'
    records = []
    selected = 0
    def checkpoint():
        counts = Counter(r['status'] for r in records)
        textures = Counter(t['sampler'] for r in records for t in r.get('texture_failures', []))
        result = {'schema_version': 1, 'note': 'Vulkan runtime smoke test; not visual fidelity or audio validation',
                  'frames_requested': args.frames, 'shader_only': args.shader_only,
                  'force_cpu_mesh': args.force_cpu_mesh, 'hdr_requested': args.hdr,
                  'limited_to': args.limit, 'texture_dir': env.get('MILKDROPVK_TEXTURE_DIR'),
                  'counts': dict(counts), 'texture_failure_counts': dict(textures.most_common()),
                  'retry_report': str(args.retry_report.resolve()) if args.retry_report else None,
                  'retry_candidates': len(retry_paths) if retry_paths is not None else None,
                  'presets': records}
        tmp = args.json.with_name(args.json.name + '.tmp')
        tmp.write_text(json.dumps(result, indent=2, ensure_ascii=False)+'\n')
        tmp.replace(args.json)
        return counts
    for index, item in enumerate(data['presets']):
        if retry_paths is not None and item['path'] not in retry_paths:
            continue
        path = Path(item['path'])
        if args.shader_only and not item['stages'] and item['parsed']:
            continue
        record = {'path': str(path), 'authored': sorted(item['stages'])}
        if not item['parsed']:
            record.update(status='not_parsed', issues=['CPU audit did not parse preset'])
        else:
            if args.limit is not None and selected >= args.limit:
                continue
            selected += 1
            log = args.logs / f'{index:04d}.log'
            record['log'] = str(log.resolve())
            record.update(run_preset(binary, path, item['stages'], args.frames, args.timeout, log, env))
        records.append(record)
        print(f'[runtime-audit] {record["status"]}: {path.name}'+
              (f' ({"; ".join(record["issues"])})' if record['issues'] else ''), flush=True)
        checkpoint()
    counts = checkpoint()
    print(f'[runtime-audit] {dict(counts)}; report: {args.json}')
    for sampler, count in Counter(t['sampler'] for r in records for t in r.get('texture_failures', [])).most_common():
        print(f'[runtime-audit] texture_failure count={count} sampler={sampler}')
    return 1 if not selected or any(r['status'] not in ('passed','not_parsed') for r in records) else 0


if __name__ == '__main__':
    raise SystemExit(main())
