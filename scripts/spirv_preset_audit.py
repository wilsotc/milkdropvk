#!/usr/bin/env python3
"""Compile the exact preset fragment sources with the renderer's glslc flags.

No display/GPU/audio device is needed. Compilation is not pipeline creation or
visual verification. Each authored warp stage requires both fragment variants.
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
VARIANTS = {'warp': ('warp_fullscreen', 'warp_mesh'), 'composite': ('composite',)}


def compile_variant(path, compiler, include, timeout):
    if not path.is_file():
        return {'status': 'missing_source', 'diagnostic': 'Translator did not emit this variant'}
    if path.stat().st_size > 100000:
        return {'status': 'source_limit', 'diagnostic': 'Renderer rejects sources larger than 100000 bytes'}
    output = path.with_suffix('.spv')
    command = [compiler, '-I' + str(include), '-fshader-stage=frag',
               '--target-env=vulkan1.1', '-O', '-o', str(output), str(path)]
    try:
        proc = subprocess.run(command, capture_output=True, text=True, errors='replace', timeout=timeout)
    except subprocess.TimeoutExpired:
        return {'status': 'timeout', 'diagnostic': f'Compiler exceeded {timeout:g} seconds'}
    except OSError as exc:
        return {'status': 'compiler_error', 'diagnostic': str(exc)}
    diagnostic = (proc.stdout + proc.stderr).strip()
    if proc.returncode != 0:
        return {'status': 'compile_failed', 'diagnostic': diagnostic, 'returncode': proc.returncode}
    if not output.is_file() or output.stat().st_size < 20 or output.read_bytes()[:4] != b'\x03\x02\x23\x07':
        return {'status': 'invalid_spirv', 'diagnostic': diagnostic or 'Missing or invalid SPIR-V header'}
    return {'status': 'compiled', 'diagnostic': diagnostic}


def run_audit(args, work):
    work.mkdir(parents=True, exist_ok=True)
    dump = work / 'sources'
    cpu_json = work / 'translation.json'
    subprocess.run([str(args.audit), '--json', str(cpu_json), '--dump-shaders', str(dump),
                    *map(str, args.presets)], check=True)
    cpu = json.loads(cpu_json.read_text())
    records = []
    tasks = []
    for index, preset in enumerate(cpu['presets']):
        record = {'path': preset['path'], 'parsed': preset['parsed'], 'stages': {}}
        records.append(record)
        for stage, variants in VARIANTS.items():
            if not preset['features'][stage + '_shader_code']:
                continue
            entry = {'status': 'not_translated', 'variants': {}}
            record['stages'][stage] = entry
            if not preset[stage + '_translated']:
                entry['diagnostic'] = [w for w in preset['warnings'] if 'shader unsupported:' in w]
                continue
            entry['status'] = 'pending'
            for variant in variants:
                tasks.append((entry, variant, dump / f'{index}_{variant}.frag'))
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures = [pool.submit(compile_variant, path, args.glslc, args.shader_dir, args.timeout)
                   for _, _, path in tasks]
        for (entry, variant, _), future in zip(tasks, futures):
            entry['variants'][variant] = future.result()
    stages = Counter()
    variant_counts = Counter()
    fully_compiled = 0
    for record in records:
        for stage, entry in record['stages'].items():
            for result in entry['variants'].values():
                variant_counts[result['status']] += 1
            if entry['status'] == 'pending':
                entry['status'] = ('compiled' if all(r['status'] == 'compiled' for r in entry['variants'].values())
                                   else 'compile_failed')
            stages[stage + '_authored'] += 1
            stages[stage + '_' + entry['status']] += 1
        if record['parsed'] and record['stages'] and all(e['status'] == 'compiled' for e in record['stages'].values()):
            fully_compiled += 1
    result = {'schema_version': 1, 'note': 'Offline fragment compilation only; not GPU pipeline or visual validation',
              'translation_summary': cpu['summary'], 'stage_counts': dict(stages),
              'variant_counts': dict(variant_counts), 'all_authored_shaders_compiled': fully_compiled,
              'presets': records}
    args.json.write_text(json.dumps(result, indent=2, ensure_ascii=False) + '\n')
    for stage in VARIANTS:
        print(f'[spirv-audit] {stage}: {stages[stage + "_compiled"]}/{stages[stage + "_authored"]} compiled')
    print(f'[spirv-audit] all_authored={fully_compiled}/{cpu["summary"]["shader_code"]}; variants={dict(variant_counts)}')
    print(f'[spirv-audit] report: {args.json}')
    return 1 if fully_compiled != cpu['summary']['shader_code'] else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('presets', type=Path, nargs='+')
    parser.add_argument('--audit', type=Path, default=ROOT / 'build/preset_audit')
    parser.add_argument('--glslc', default='glslc')
    parser.add_argument('--shader-dir', type=Path, default=ROOT / 'shaders')
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--timeout', type=float, default=30)
    parser.add_argument('--json', type=Path, required=True)
    parser.add_argument('--keep-work', type=Path, help='Keep GLSL, SPIR-V and CPU JSON in a new directory')
    args = parser.parse_args()
    args.audit = args.audit.resolve()
    args.shader_dir = args.shader_dir.resolve()
    args.glslc = shutil.which(args.glslc)
    if not args.glslc or not args.audit.is_file() or not args.shader_dir.is_dir() or args.jobs < 1 or args.timeout <= 0:
        parser.error('Require glslc, built preset_audit, shader include directory, positive jobs and timeout')
    if args.keep_work:
        if args.keep_work.exists():
            parser.error('--keep-work must name a new directory')
        return run_audit(args, args.keep_work.resolve())
    with tempfile.TemporaryDirectory(prefix='milkdropvk-spirv-') as tmp:
        return run_audit(args, Path(tmp))


if __name__ == '__main__':
    raise SystemExit(main())
