#!/usr/bin/env python3
"""Capture projectMSDL and MilkDropVK preset frame sequences for visual comparison.

Linux/X11 or XWayland capture with xdotool + xwd + ImageMagick.
These are *controlled observational* captures, not frame-exact deterministic replays.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import re
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
import wave
from datetime import datetime, timezone
from pathlib import Path


def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open('rb') as stream:
        for data in iter(lambda: stream.read(1024 * 1024), b''):
            h.update(data)
    return h.hexdigest()


def case_slug(path: Path) -> str:
    short = re.sub(r'[^a-z0-9]+', '-', path.stem.lower()).strip('-')[:55].strip('-')
    return f'{short}-{hashlib.sha256(path.name.encode()).hexdigest()[:8]}'


def parse_times(value: str) -> list[float]:
    try:
        times = [float(x) for x in value.split(',')]
    except ValueError as ex:
        raise argparse.ArgumentTypeError('times must be comma-separated seconds') from ex
    if not times or any(not math.isfinite(x) or x <= 0 or x > 300 for x in times):
        raise argparse.ArgumentTypeError('times must be finite numbers in (0, 300]')
    if len(set(times)) != len(times):
        raise argparse.ArgumentTypeError('duplicate capture times')
    return sorted(times)


def write_audio(path: Path, duration: float, rate: int = 48000) -> None:
    if not math.isfinite(duration) or not (1 <= duration <= 300):
        raise ValueError('duration must be between 1 and 300 seconds')
    path.parent.mkdir(parents=True, exist_ok=True)
    # Deterministic audio: 3 tones, slow sweeps, alternating stereo phase,
    # and 2Hz decaying beat impulses. No RNG or third-party packages.
    with wave.open(str(path), 'wb') as out:
        out.setnchannels(2)
        out.setsampwidth(2)
        out.setframerate(rate)
        for start in range(0, int(duration * rate), 4096):
            end = min(start + 4096, int(duration * rate))
            data = bytearray()
            for i in range(start, end):
                t = i / rate
                pulse = math.exp(-25.0 * (t % 0.5))
                p = 2 * math.pi * (105 * t + 8 * math.sin(2 * math.pi * 0.17 * t))
                tone = 0.24 * math.sin(p) + 0.16 * math.sin(2 * math.pi * 440 * t)
                tone += 0.09 * math.sin(2 * math.pi * 1520 * t + math.sin(2 * math.pi * .3 * t))
                left = max(-1.0, min(1.0, tone + 0.26 * pulse * math.sin(2 * math.pi * 67 * t)))
                right = max(-1.0, min(1.0, tone * 0.87 + 0.26 * pulse * math.sin(2 * math.pi * 75 * t)))
                data.extend(struct.pack('<hh', round(left * 32767), round(right * 32767)))
            out.writeframesraw(data)
    print(f'[audio] {path} ({duration:.1f}s, {rate}Hz stereo PCM16, SHA256 {digest(path)[:16]})')


def require_tools(*names: str) -> None:
    missing = [name for name in names if not shutil.which(name)]
    if missing:
        raise RuntimeError(f'missing commands: {", ".join(missing)}. See FIDELITY_CAPTURE.md')
    if not os.environ.get('DISPLAY'):
        raise RuntimeError('DISPLAY is unset; run in the graphical desktop (X11 or XWayland)')


def x11_window(pid: int, process: subprocess.Popen, timeout: float = 35.0) -> int:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError(f'renderer exited with code {process.returncode} before opening its window')
        result = subprocess.run(['xdotool', 'search', '--onlyvisible', '--pid', str(pid)],
                                capture_output=True, text=True, check=False)
        ids = [int(x) for x in result.stdout.split() if x.isdecimal()]
        # A single running renderer owns one main visible window in our capture.
        if ids:
            return ids[-1]
        time.sleep(.25)
    raise RuntimeError(f'no visible X11 window for PID {pid} within {timeout}s; '
                       'check SDL_VIDEODRIVER=x11, XWayland and the renderer log')


def window_size(window_id: int) -> tuple[int, int]:
    result = subprocess.run(['xdotool', 'getwindowgeometry', '--shell', str(window_id)],
                            check=True, capture_output=True, text=True)
    values = dict(line.split('=', 1) for line in result.stdout.splitlines() if '=' in line)
    return int(values['WIDTH']), int(values['HEIGHT'])


def window_title(window_id: int) -> str:
    result = subprocess.run(['xdotool', 'getwindowname', str(window_id)],
                            capture_output=True, text=True, check=False)
    return result.stdout.strip()


def screenshot(window_id: int, path: Path, width: int, height: int) -> None:
    # The X11 window ID selects its actual client pixels; no mouse rectangle,
    # desktop panels, terminal, or manually estimated crop coordinates.
    with tempfile.TemporaryDirectory(prefix='milkdrop-xwd-') as tmp:
        xwd_path = Path(tmp) / 'window.xwd'
        subprocess.run(['xwd', '-silent', '-id', str(window_id), '-out', str(xwd_path)],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        subprocess.run(['magick', str(xwd_path), '-strip', str(path)], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    from PIL import Image
    with Image.open(path) as img:
        if img.size != (width, height):
            path.unlink(missing_ok=True)
            raise RuntimeError(f'captured {img.size}, expected {(width, height)}; '
                               'do not resize screenshots before comparing')


def reference_config(config_home: Path, preset_folder: Path, args: argparse.Namespace) -> Path:
    path = config_home / 'projectM' / 'projectMSDL.properties'
    path.parent.mkdir(parents=True, exist_ok=True)
    lines = [
        'window.fullscreen = false',
        'window.borderless = false',
        f'window.width = {args.width}',
        f'window.height = {args.height}',
        'window.displayPresetNameInTitle = true',
        'window.waitForVerticalSync = false',
        'window.adaptiveVerticalSync = false',
        'projectM.enableSplash = false',
        'projectM.displayDuration = 3600',
        'projectM.shuffleEnabled = false',
        'projectM.presetLocked = true',
        f'projectM.fps = {args.fps}',
        f'projectM.meshX = {args.mesh.split("x")[0]}',
        f'projectM.meshY = {args.mesh.split("x")[1]}',
        'projectM.hardCutsEnabled = false',
        'projectM.transitionDuration = 0',
        'projectM.aspectCorrectionEnabled = true',
        f'projectM.presetPath = {preset_folder}',
    ]
    if args.texture_path:
        lines.append(f'projectM.texturePath = {Path(args.texture_path).resolve()}')
    path.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    return path


def process_cleanup(proc: subprocess.Popen | None) -> None:
    if proc is None or proc.poll() is not None:
        return
    try:
        os.killpg(proc.pid, signal.SIGTERM)
        proc.wait(timeout=5)
    except (ProcessLookupError, subprocess.TimeoutExpired):
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        proc.wait(timeout=5)


def capture(args: argparse.Namespace) -> dict:
    preset = Path(args.preset).expanduser().resolve(strict=True)
    audio = Path(args.audio).expanduser().resolve(strict=True)
    if preset.suffix.lower() != '.milk':
        raise ValueError(f'not a .milk file: {preset}')
    with wave.open(str(audio), 'rb') as w:
        audio_length = w.getnframes() / w.getframerate()
    if args.times[-1] >= audio_length - 0.5:
        raise ValueError(f'audio length {audio_length:.2f}s is too short for capture at {args.times[-1]}s')
    require_tools('xdotool', 'xwd', 'magick', 'pw-play')
    if args.renderer == 'reference' and not shutil.which(args.projectm_bin):
        raise RuntimeError(f'projectMSDL executable not found: {args.projectm_bin}')
    try:
        from PIL import Image  # noqa: F401
    except ImportError as ex:
        raise RuntimeError('python-pillow required: sudo pacman -S python-pillow') from ex
    dest = Path(args.output).expanduser().resolve()
    dest.mkdir(parents=True, exist_ok=True)
    manifest = {
        'schema_version': 1,
        'renderer': args.renderer,
        'preset': str(preset),
        'preset_sha256': digest(preset),
        'audio': str(audio),
        'audio_sha256': digest(audio),
        'audio_duration_seconds': audio_length,
        'audio_route': 'default PipeWire playback; renderer capture device must be configured to monitor it',
        'window_pixels': [args.width, args.height],
        'mesh': args.mesh,
        'fps': args.fps,
        'warmup_seconds': args.warmup,
        'timestamp_utc': datetime.now(timezone.utc).isoformat(),
        'capture_script_sha256': digest(Path(__file__)),
        'display': os.environ.get('DISPLAY', ''),
        'session_type': os.environ.get('XDG_SESSION_TYPE', ''),
        'sdl_videodriver': 'x11',
        'timebase': 'elapsed wall time after pw-play subprocess startup, not exact audio clock',
        'deterministic': False,
        'frames': [],
    }
    app_proc = audio_proc = None
    log_handle = None
    try:
        with tempfile.TemporaryDirectory(prefix='milkdrop-preset-') as tmp:
            only_preset = Path(tmp) / 'presets'
            only_preset.mkdir()
            (only_preset / preset.name).symlink_to(preset)
            env = os.environ.copy()
            env['SDL_VIDEODRIVER'] = 'x11'
            if args.renderer == 'reference':
                # Isolate projectMSDL's config from the user's daily settings.
                conf_home = dest / '.projectm-config'
                path = reference_config(conf_home, only_preset, args)
                env['XDG_CONFIG_HOME'] = str(conf_home)
                executable = shutil.which(args.projectm_bin)
                manifest['renderer_binary_sha256'] = digest(Path(executable)) if executable else None
                command = [args.projectm_bin, '--presetPath', str(only_preset)]
                if args.texture_path:
                    command += ['--texturePath', str(Path(args.texture_path).expanduser().resolve())]
                manifest['projectm_config'] = path.read_text(encoding='utf-8')
            else:
                binary = str(Path(args.milkdropvk_bin).expanduser().resolve(strict=True))
                manifest['renderer_binary_sha256'] = digest(Path(binary))
                command = [binary, '--preset', str(preset), '--mesh', args.mesh, '--fps', str(args.fps)]
            manifest['command'] = command
            print(f'[{args.renderer}] running: {" ".join(command)}', flush=True)
            log_handle = (dest / 'renderer.log').open('w', encoding='utf-8')
            app_proc = subprocess.Popen(command, stdout=log_handle, stderr=subprocess.STDOUT,
                                        env=env, start_new_session=True)
            wid = x11_window(app_proc.pid, app_proc)
            manifest['window_id'] = wid
            manifest['window_title'] = window_title(wid)
            size = window_size(wid)
            if size != (args.width, args.height):
                raise RuntimeError(f'{args.renderer} window client size {size} != requested '
                                   f'{(args.width, args.height)}; check compositor scaling')
            print(f'[{args.renderer}] window {wid}: {size}, {manifest["window_title"]!r}', flush=True)
            time.sleep(args.warmup)
            manifest['window_title_after_warmup'] = window_title(wid)
            if args.renderer == 'reference' and preset.stem.lower()[:12] not in \
                    manifest['window_title_after_warmup'].lower():
                print('[reference] note: window title does not confirm exact preset; '
                      'visually verify reference output and renderer.log', flush=True)
            if app_proc.poll() is not None:
                raise RuntimeError(f'renderer exited before capture, check {dest / "renderer.log"}')
            audio_proc = subprocess.Popen(['pw-play', str(audio)], start_new_session=True,
                                          stdout=subprocess.DEVNULL, stderr=log_handle)
            start = time.monotonic()
            manifest['audio_pid'] = audio_proc.pid
            for requested in args.times:
                until = start + requested
                while time.monotonic() < until:
                    if app_proc.poll() is not None:
                        raise RuntimeError('renderer exited during capture')
                    if audio_proc.poll() is not None and time.monotonic() < until - 0.2:
                        raise RuntimeError('pw-play exited early; inspect renderer.log and audio device')
                    time.sleep(max(.001, min(.1, until - time.monotonic())))
                name = f'frame_{requested:07.3f}.png'
                screenshot(wid, dest / name, args.width, args.height)
                actual = time.monotonic() - start
                manifest['frames'].append({'requested_seconds': requested, 'captured_seconds': round(actual, 4),
                                           'file': name, 'sha256': digest(dest / name)})
                print(f'[{args.renderer}] {name} audio+{actual:.2f}s', flush=True)
            manifest['status'] = 'captured'
    except Exception as ex:
        manifest['status'] = 'error'
        manifest['error'] = str(ex)
        raise
    finally:
        process_cleanup(audio_proc)
        process_cleanup(app_proc)
        if log_handle:
            log_handle.close()
        (dest / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
    return manifest


def suite(args: argparse.Namespace) -> None:
    data = json.loads(Path(args.cases).read_text(encoding='utf-8'))
    cases = data['selected']
    groups = set(args.groups.split(',')) if args.groups else None
    if groups:
        cases = [c for c in cases if c['group'] in groups]
    if args.max_cases:
        cases = cases[:args.max_cases]
    if not cases:
        raise RuntimeError('no selected cases matched --groups')
    out = Path(args.output).expanduser().resolve()
    print(f'[suite] {len(cases)} presets, {len(args.times)} times, 2 renderers, root {out}')
    plan = []
    for entry in cases:
        preset = Path(entry['path']).expanduser()
        slug = case_slug(preset)
        plan.append({'group': entry['group'], 'preset': str(preset), 'slug': slug})
        print(f'  {entry["group"]}: {preset.name}')
    if args.dry_run:
        print('[suite] dry-run: no renderers launched; no capture files created')
        return
    out.mkdir(parents=True, exist_ok=True)
    (out / 'plan.json').write_text(json.dumps({'cases': plan, 'times': args.times}, indent=2) + '\n')
    failures = []
    for item in plan:
        root = out / item['slug']
        for renderer in ('reference', 'candidate'):
            job = argparse.Namespace(**vars(args))
            job.renderer = renderer
            job.preset = item['preset']
            job.output = root / renderer
            try:
                capture(job)
            except Exception as exc:
                failures.append(f'{item["slug"]}/{renderer}: {exc}')
                print(f'[suite] ERROR {failures[-1]}', file=sys.stderr)
                # Missing reference makes comparison meaningless: continue to next case.
                break
        else:
            from fidelity_compare import compare_pair
            try:
                compare_pair(root / 'reference', root / 'candidate', root / 'comparison')
                if args.repeat_reference:
                    job = argparse.Namespace(**vars(args))
                    job.renderer = 'reference'
                    job.preset = item['preset']
                    job.output = root / 'reference-repeat'
                    capture(job)
                    stable = compare_pair(root / 'reference', root / 'reference-repeat',
                                          root / 'reference-stability',
                                          candidate_engine='projectMSDL (repeat)')
                    (root / 'reference-stability-mae.json').write_text(json.dumps({
                        'same_engine_mean_mae': stable['average_mae'],
                        'explanation': 'Repeat-to-repeat variation: minimum useful context when interpreting candidate errors',
                    }, indent=2) + '\n')
            except Exception as exc:
                failures.append(f'{item["slug"]}/comparison: {exc}')
                print(f'[suite] ERROR {failures[-1]}', file=sys.stderr)
    from fidelity_compare import suite_index
    suite_index(out)
    result = {'cases': plan, 'failures': failures, 'success': not failures}
    (out / 'suite-result.json').write_text(json.dumps(result, indent=2) + '\n')
    if failures:
        raise RuntimeError(f'{len(failures)} capture(s)/comparison(s) failed; inspect {out / "suite-result.json"}')


def add_shared(p: argparse.ArgumentParser) -> None:
    p.add_argument('--audio', default='reports/fidelity/reference-audio.wav')
    p.add_argument('--output', default='reports/fidelity')
    p.add_argument('--times', type=parse_times, default=[2.0, 5.0, 10.0, 15.0])
    p.add_argument('--fps', type=int, default=60)
    p.add_argument('--width', type=int, default=1600)
    p.add_argument('--height', type=int, default=900)
    p.add_argument('--mesh', default='64x48')
    p.add_argument('--warmup', type=float, default=2.0)
    p.add_argument('--projectm-bin', default='projectMSDL')
    p.add_argument('--milkdropvk-bin', default='./build/milkdropvk')
    p.add_argument('--texture-path', default=None)


def main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='action', required=True)
    audio_parser = sub.add_parser('audio', help='make deterministic PCM test audio')
    audio_parser.add_argument('--output', default='reports/fidelity/reference-audio.wav')
    audio_parser.add_argument('--duration', type=float, default=24.0)
    cap = sub.add_parser('capture', help='capture one preset and one renderer')
    add_shared(cap)
    cap.add_argument('--preset', required=True)
    cap.add_argument('--renderer', choices=['reference', 'candidate'], required=True)
    batch = sub.add_parser('suite', help='capture projectMSDL and MilkDropVK, then compare')
    add_shared(batch)
    batch.add_argument('--cases', default='reports/visual-test-cases.json')
    batch.add_argument('--groups', default='baseline,builtin_wave_modes')
    batch.add_argument('--max-cases', type=int, default=4)
    batch.add_argument('--dry-run', action='store_true')
    batch.add_argument('--repeat-reference', action='store_true',
                       help='capture projectMSDL twice and estimate reference-to-reference variability')
    args = parser.parse_args(argv)
    if args.action == 'audio':
        write_audio(Path(args.output), args.duration)
        return
    if not (1 <= args.fps <= 360):
        parser.error('--fps must be 1..360 for comparative capture')
    if args.width < 100 or args.height < 100:
        parser.error('--width and --height must be >=100')
    if not re.fullmatch(r'\d+x\d+', args.mesh):
        parser.error('--mesh must have COLSxROWS syntax')
    if args.warmup < 0 or args.warmup > 30:
        parser.error('--warmup must be between 0 and 30 seconds')
    if args.action == 'capture':
        capture(args)
    else:
        suite(args)


if __name__ == '__main__':
    try:
        main()
    except (RuntimeError, ValueError, OSError, subprocess.CalledProcessError) as exc:
        sys.exit(f'[fidelity] ERROR: {exc}')
