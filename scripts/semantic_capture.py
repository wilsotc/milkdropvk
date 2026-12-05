#!/usr/bin/env python3
"""Capture several frames of each fixed-step Venus replay with controlled audio."""
import argparse
from collections import Counter
import json
import math
import os
from pathlib import Path
import resource
import struct
import wave

from PIL import Image

from collection_compatibility import PROBE, VALIDATION_ERROR, VALIDATION_LAYER, source_features
from fidelity_capture import (capture_runtime, digest, headless_wayland, parse_frames, require_tools,
                              verify_venus_capture)
from runtime_preset_audit import ROOT, run_preset

PROFILES = ('silence', 'broadband', 'bass', 'treble')


def write_profile(path, profile, seconds):
    rate = 48000
    with wave.open(str(path), 'wb') as stream:
        stream.setparams((2, 2, rate, 0, 'NONE', 'not compressed'))
        for second in range(seconds):
            block = bytearray()
            for j in range(rate):
                t = second + j / rate

                def tone(f, phase=0):
                    return math.sin(math.tau * f * t + phase)

                if profile == 'broadband':
                    kick = math.exp(-19 * (t % 0.5))
                    accent = math.exp(-28 * ((t + 0.25) % 0.5))
                    low = (0.08 + 0.25 * kick) * tone(63) + 0.09 * tone(122)
                    mid = (0.11 + 0.03 * tone(0.43)) * tone(412) + 0.05 * tone(1109)
                    high = accent * (0.085 * tone(2783) + 0.065 * tone(4777, 0.2) + 0.045 * tone(6599, 0.5))
                    left = low + mid + high
                    right = low + 0.08 * tone(437, 0.3) + 0.045 * tone(1277) + 0.9 * high
                else:
                    # Leave one second to establish the quiet baseline. The
                    # target band rises during each later whole-second pulse.
                    amp = 0.4 if second >= 1 and 0.15 < j / rate < 0.55 else 0.008
                    pulse = amp * tone(125 if profile == 'bass' else 4200)
                    left = right = pulse + 0.05 * tone(440)
                block.extend(struct.pack('<hh', round(left * 32767), round(right * 32767)))
            stream.writeframesraw(block)


def run_condition(args, preset, label, profile, audio, session, out, env):
    capture_dir = session / 'frames'
    if len(args.frames) == 1:
        capture_path = capture_dir / f'frame_{args.frames[0]}.ppm'
    else:
        capture_path = capture_dir
    # Each condition owns a fresh scratch subdirectory and a fresh renderer.
    capture_dir.mkdir(parents=True)
    log_path = out / (label + '.log')
    expected = source_features(preset)[1]
    run_env = {**env, 'MILKDROPVK_PRESENT_CAPTURE': '1',
               'MILKDROPVK_PRESENT_CAPTURE_FRAME': ','.join(map(str, args.frames)),
               'MILKDROPVK_PRESENT_CAPTURE_PATH': str(capture_path)}
    end = args.frames[-1]
    result = run_preset(args.renderer, preset, expected, end, args.timeout, log_path, run_env, fps=0, audio=audio)
    log = log_path.read_text(errors='replace')
    errors = list(dict.fromkeys(VALIDATION_ERROR.findall(log)))
    record = {'preset': str(preset), 'preset_sha256': digest(preset), 'profile': profile,
              'audio_sha256': digest(audio) if audio else None, 'authored': expected, 'log': log_path.name,
              'runtime_status': result['status'], 'returncode': result.get('returncode'), 'seconds': result.get('seconds'),
              'validation_active': VALIDATION_LAYER in log, 'validation_errors': errors, 'issues': result['issues'],
              'frames': []}
    if errors or not record['validation_active']:
        record['runtime_status'] = 'failed'
        record['issues'].append('Khronos validation failed or was unavailable')
    if result['status'] in ('timeout', 'launch_failed'):
        return record
    captures = {int(f): (int(nonblack), fnv) for f, _, nonblack, _, fnv in PROBE.findall(log)}
    try:
        for n in args.frames:
            info = verify_venus_capture(log, n, completed_frames=end)
            path = capture_dir / f'frame_{n}.ppm'
            name = f'{label}-{n:05d}.png'
            with Image.open(path) as image:
                if image.size != (1600, 900) or image.mode != 'RGB':
                    raise ValueError('unexpected captured PNG dimensions or pixel format')
                image.save(out / name)
            nonblack, fnv = captures[n]
            record['frames'].append({**info, 'frame': n, 'time': (n - 1) / 60, 'nonblack': nonblack,
                                     'fnv64': fnv, 'image': name, 'sha256': digest(out / name)})
    except (KeyError, RuntimeError, ValueError, OSError) as exc:
        record['runtime_status'] = 'failed'
        record['issues'].append(str(exc))
    return record


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('presets', nargs='+', type=Path)
    ap.add_argument('--renderer', type=Path, default=ROOT / 'build-aipc/milkdropvk')
    ap.add_argument('--texture-dir', type=Path, required=True)
    ap.add_argument('--frames', type=parse_frames, default=[121, 481, 1201])
    ap.add_argument('--profiles', nargs='+', choices=PROFILES, default=PROFILES)
    ap.add_argument('--timeout', type=float, default=180)
    ap.add_argument('--output', type=Path, required=True)
    args = ap.parse_args()
    if not math.isfinite(args.timeout) or args.timeout <= 0:
        ap.error('--timeout must be positive and finite')
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    require_tools('gnome-shell', 'dbus-run-session', x11=False)
    args.renderer = args.renderer.resolve(strict=True)
    texture_dir = args.texture_dir.resolve(strict=True)
    if not texture_dir.is_dir():
        ap.error('--texture-dir must be a directory')
    presets = [p.resolve(strict=True) for p in args.presets]
    if any(p.suffix.lower() != '.milk' or not p.is_file() for p in presets):
        ap.error('Expected .milk files')
    out = args.output.resolve()
    out.mkdir(parents=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith(('MILKDROPVK_', 'VK_'))
           or k in ('VK_ADD_LAYER_PATH', 'VK_LAYER_PATH')}
    env.update(VK_DRIVER_FILES='/usr/share/vulkan/icd.d/virtio_icd.json',
               VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation', VK_LOADER_DEBUG='layer',
               SDL_VIDEODRIVER='wayland', SDL_AUDIODRIVER='dummy', MILKDROPVK_TEXTURE_DIR=str(texture_dir))
    audio = {}
    for profile in dict.fromkeys(args.profiles):
        audio[profile] = None
        if profile != 'silence':
            audio[profile] = out / f'{profile}.wav'
            write_profile(audio[profile], profile, math.ceil(args.frames[-1] / 60) + 1)
    summary = {'schema_version': 1, 'virtual_fps': 60, 'frames': args.frames,
               'renderer': str(args.renderer), 'renderer_sha256': digest(args.renderer),
               'audio': {p: {'file': f.name, 'sha256': digest(f)} if f else None for p, f in audio.items()},
               'texture_dir': str(texture_dir), 'icd': env['VK_DRIVER_FILES'], 'conditions': []}
    with capture_runtime() as tmp, headless_wayland(env, tmp, out / 'compositor.log'):
        for i, preset in enumerate(presets, 1):
            for profile, wav in audio.items():
                name = f'{i:02d}-{profile}'
                result = run_condition(args, preset, name, profile, wav, Path(tmp) / name, out, env)
                summary['conditions'].append(result)
                (out / 'summary.json').write_text(json.dumps(summary, ensure_ascii=False, indent=2) + '\n')
                print(preset.name, profile, result['runtime_status'],
                      [f['nonblack'] for f in result['frames']], flush=True)
    counts = Counter(row['runtime_status'] for row in summary['conditions'])
    print(dict(counts))
    return 0 if counts.keys() == {'passed'} else 1


if __name__ == '__main__':
    raise SystemExit(main())
