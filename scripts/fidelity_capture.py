#!/usr/bin/env python3
"""Capture projectMSDL and MilkDropVK preset frame sequences for visual comparison.

Native Wayland Vulkan framebuffer readback on Venus, or observational
X11/XWayland captures using xdotool, xwd and ImageMagick.
"""
from __future__ import annotations

import argparse
from contextlib import contextmanager, nullcontext
import ctypes
import hashlib
import json
import math
import os
import re
import select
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


def require_tools(*names: str, x11: bool = True) -> None:
    missing = [name for name in names if not shutil.which(name)]
    if missing:
        raise RuntimeError(f'missing commands: {", ".join(missing)}. See FIDELITY_CAPTURE.md')
    if x11 and not os.environ.get('DISPLAY'):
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


def verify_window_size(window_id: int, width: int, height: int, *,
                       settle_samples: int = 2, interval: float = .15) -> tuple[int, int]:
    """Accept only a stable exact client size (no scaling or image interpolation)."""
    expected = (width, height)
    last = window_size(window_id)
    if last != expected:
        return last
    for _ in range(settle_samples - 1):
        time.sleep(interval)
        last = window_size(window_id)
        if last != expected:
            return last
    return last


def ensure_reference_window_size(window_id: int, width: int, height: int,
                                 *, timeout: float = 6.0) -> dict:
    """Resize a mis-sized projectMSDL X11 client; fail if the WM refuses.

    Some projectMSDL packages start at 512x512 or inherit fullscreen. GNOME/
    XWayland may disregard configured initial dimensions. We request the actual
    client geometry via X11 *before* starting the audio clock. xdotool --sync
    is intentionally avoided: it can wait forever when the WM ignores a request.
    """
    requested = (width, height)
    before = window_size(window_id)
    info = {'initial': list(before), 'requested': list(requested),
            'attempted_resize': before != requested, 'commands': []}
    if before == requested:
        final = verify_window_size(window_id, width, height)
        if final == requested:
            info['final'] = list(final)
            return info

    def send(*args: str) -> None:
        try:
            result = subprocess.run(['xdotool', *args], text=True, capture_output=True,
                                    check=False, timeout=3)
            info['commands'].append({'args': list(args), 'returncode': result.returncode,
                                     'stderr': result.stderr.strip()[:300]})
        except subprocess.TimeoutExpired:
            info['commands'].append({'args': list(args), 'error': 'timed out'})

    # Release fullscreen/maximized EWMH state, especially when projectMSDL
    # opens as the full 6144x3318 XWayland virtual screen.
    for property_name in ('FULLSCREEN', 'MAXIMIZED_VERT', 'MAXIMIZED_HORZ'):
        send('windowstate', '--remove', property_name, str(window_id))
    deadline = time.monotonic() + timeout
    last = before
    attempts = 0
    while time.monotonic() < deadline:
        attempts += 1
        send('windowsize', str(window_id), str(width), str(height))
        # Some WMs take a few hundred milliseconds to relay the configure event.
        for _ in range(8):
            time.sleep(.12)
            last = verify_window_size(window_id, width, height, interval=.12)
            if last == requested:
                info.update({'final': list(last), 'attempts': attempts})
                return info
            if time.monotonic() >= deadline:
                break
    info.update({'final': list(last), 'attempts': attempts})
    raise RuntimeError(
        f'projectMSDL window remained {last}, expected {requested} after '
        f'{attempts} X11 resize request(s); see renderer.log and manifest.json. '
        'Try manually: xdotool windowstate --remove FULLSCREEN <window-id> && '
        f'xdotool windowsize <window-id> {width} {height}. '
        'If GNOME/XWayland refuses the size, try an X11 desktop session.')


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



def legacy_reference_config(home: Path, preset_folder: Path, args: argparse.Namespace) -> Path:
    """projectMSDL 3.1.x reads ~/.projectM/config.inp, not XDG properties."""
    path = home / '.projectM' / 'config.inp'
    path.parent.mkdir(parents=True, exist_ok=True)
    mx, my = args.mesh.split('x')
    lines = [
        'Fullscreen = false',
        f'Window Width = {args.width}',
        f'Window Height = {args.height}',
        f'FPS = {args.fps}',
        f'Mesh X = {mx}',
        f'Mesh Y = {my}',
        'Texture Size = 1024',
        f'Preset Path = {preset_folder}',
        'Preset Duration = 3600',
        'Smooth Preset Duration = 0',
        'Smooth Transition Duration = 0',
        'Hard Cuts Enabled = false',
        'Shuffle Enabled = false',
        'Easter Egg Parameter = 0',
        'Aspect Correction = true',
    ]
    path.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    return path


def log_text(path: Path) -> str:
    return path.read_text(encoding='utf-8', errors='replace') if path.exists() else ''


class LinuxPresetOpenProbe:
    """Watch an isolated real preset for OPEN events without tracing the renderer.

    Legacy projectM 3.x does not reliably log which preset is currently active.
    An open event after asking it to advance is stronger evidence than merely
    pointing Preset Path at a directory, although not proof of visual fidelity.
    """
    _IN_OPEN = 0x00000020

    def __init__(self, path: Path):
        libc = ctypes.CDLL(None, use_errno=True)
        libc.inotify_init1.argtypes = [ctypes.c_int]
        libc.inotify_init1.restype = ctypes.c_int
        libc.inotify_add_watch.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_uint32]
        libc.inotify_add_watch.restype = ctypes.c_int
        fd = libc.inotify_init1(os.O_NONBLOCK | os.O_CLOEXEC)
        if fd < 0:
            raise OSError(ctypes.get_errno(), 'inotify_init1')
        watch = libc.inotify_add_watch(fd, os.fsencode(path), self._IN_OPEN)
        if watch < 0:
            err = ctypes.get_errno()
            os.close(fd)
            raise OSError(err, f'inotify_add_watch({path})')
        self.fd = fd
        self.path = path

    def take_open_events(self) -> int:
        count = 0
        while True:
            try:
                data = os.read(self.fd, 8192)
            except BlockingIOError:
                break
            if not data:
                break
            offset = 0
            while offset + 16 <= len(data):
                # struct inotify_event {int wd; uint32 mask,cookie,len; char name[];}
                _, mask, _, length = struct.unpack_from('iIII', data, offset)
                offset += 16 + length
                if mask & self._IN_OPEN:
                    count += 1
        return count

    def wait_for_open(self, timeout: float) -> bool:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if self.take_open_events():
                return True
            select.select([self.fd], [], [], min(.1, max(0.0, deadline - time.monotonic())))
        return self.take_open_events() > 0

    def close(self) -> None:
        if self.fd is not None:
            os.close(self.fd)
            self.fd = None


def reference_preset_verified(log: str, title: str, preset: Path) -> bool:
    """Require evidence from projectMSDL itself, never infer from playlist path.

    projectM 3 prints [PresetFactory] url is ... or 'Displaying preset'.
    projectM 4 may put the currently selected preset name in the title.
    """
    name = preset.name.casefold()
    log_lines = log.casefold().splitlines()
    evidence = [line for line in log_lines if ('presetfactory' in line or
                 'displaying preset:' in line or 'loaded preset:' in line)]
    return any(name in line for line in evidence) or name.removesuffix('.milk') in title.casefold()


def ensure_reference_preset(window_id: int, log_path: Path, preset: Path,
                            config_path: Path, backend: str,
                            open_probe: LinuxPresetOpenProbe | None = None,
                            navigation: str = 'auto') -> dict:
    """Verify a selected preset with logs or an observed legacy file open.

    projectM 3.1.x does not consistently print a preset name. Force 'next'
    from the idle/logo preset, with a single REAL .milk file in Preset Path.
    A file open during/after the forced switch proves that the renderer read
    the requested file; it cannot guarantee successfully rendered contents.
    """
    log = log_text(log_path)
    if backend == 'legacy':
        found = re.search(r'\[projectM\] config file: (.+)', log)
        if found and Path(found.group(1).strip()).resolve() != config_path.resolve():
            raise RuntimeError('projectMSDL ignored isolated config: it read '
                               f'{found.group(1).strip()} rather than {config_path}')
        if not found:
            raise RuntimeError('projectMSDL did not report loading the isolated legacy '
                               f'config {config_path}; inspect renderer.log')

    if navigation == 'manual' and backend == 'legacy':
        # XSendEvent is often ignored by SDL; XTest is unreliable under Wayland.
        # Manual input avoids GNOME's desktop-control permission flow entirely.
        if open_probe is None:
            raise RuntimeError('manual legacy navigation requires the preset file-open probe')
        if not sys.stdin.isatty():
            raise RuntimeError('--reference-navigation manual needs an interactive terminal')
        # An inotify IN_OPEN event survives a short-lived read/close. Preserve
        # startup events: the one-file playlist can load the preset immediately,
        # and pressing N on an already-active singleton may not reopen it.
        startup_opens = open_probe.take_open_events()
        print('\n[reference] MANUAL PRESET SELECTION', flush=True)
        print(f'  Expected: {preset.name}', flush=True)
        if startup_opens:
            print(f'  Observed {startup_opens} preset file open(s) during startup.', flush=True)
        else:
            print('  No preset file open observed during startup.', flush=True)
        print('  1. Bring the projectM Visualizer window to the foreground.', flush=True)
        print('  2. Press F3 to display the active preset name.', flush=True)
        print('  3. If the logo/another preset is showing, press physical N once.', flush=True)
        print('  4. Verify the displayed name EXACTLY matches the expected preset.', flush=True)
        print('  5. Hide the F3 overlay before capturing.', flush=True)
        print('  6. Return to this terminal. Type YES only if the match is exact.', flush=True)
        answer = input('[reference] Confirm exact expected preset is visible [YES/no]: ').strip()
        if answer != 'YES':
            raise RuntimeError('manual reference preset confirmation declined')
        navigation_opens = open_probe.take_open_events()
        if not startup_opens and not navigation_opens:
            # A slow read may be in flight; wait briefly, without requesting
            # another shortcut or granting remote desktop control.
            navigation_opens = int(open_probe.wait_for_open(1.5))
        if not startup_opens and not navigation_opens:
            raise RuntimeError('no file-open event for the staged .milk preset '
                               'during startup or manual selection. IN_OPEN is '
                               'event-based and does not miss brief read/close calls; '
                               'the playlist may be empty, the configuration path '
                               'may be ignored, or projectM may display another '
                               'preset. Do not treat the image as a verified reference.')
        method = ('startup inotify file open + F3 human confirmation'
                  if startup_opens else
                  'manual navigation inotify file open + F3 human confirmation')
        print(f'[reference] confirmed preset: {preset.name} '
              f'(startup_opens={startup_opens}, selection_opens={navigation_opens})',
              flush=True)
        return {'verified': True, 'preset': preset.name,
                'method': method,
                'startup_open_events': startup_opens,
                'selection_open_events': navigation_opens,
                'human_confirmed': True,
                'visual_confirmation': 'operator confirmed exact preset name using F3'}

    for attempt in range(3):
        if reference_preset_verified(log, window_title(window_id), preset):
            print(f'[reference] confirmed preset from renderer output: {preset.name}', flush=True)
            return {'verified': True, 'preset': preset.name,
                    'method': 'renderer output or window title'}
        if backend != 'legacy':
            break
        if open_probe is None:
            raise RuntimeError('legacy projectMSDL needs a file-open probe to verify preset loading')
        # Ignore any OPEN from directory scanning before the explicit switch.
        open_probe.take_open_events()
        if attempt == 0:
            command = ['xdotool', 'key', '--clearmodifiers', '--window',
                       str(window_id), 'n']
        else:
            # XSendEvent may be ignored by SDL on some XWayland desktops;
            # XTest events to the focused window are the fallback.
            subprocess.run(['xdotool', 'windowactivate', str(window_id)],
                           check=True, capture_output=True, timeout=4)
            command = ['xdotool', 'key', '--clearmodifiers', 'n']
        subprocess.run(command, check=True, capture_output=True, timeout=4)
        if open_probe.wait_for_open(1.6):
            print(f'[reference] observed projectMSDL open preset: {preset.name}', flush=True)
            return {'verified': True, 'preset': preset.name,
                    'method': 'inotify file open after explicit next-preset command',
                    'visual_confirmation': 'not independently verified'}
        log = log_text(log_path)
    raise RuntimeError(f'projectMSDL never reported or opened {preset.name!r} after '
                       'three next-preset attempts. The renderer may be on its built-in '
                       'logo, the isolated playlist may be empty, or synthetic keypresses '
                       'may be ignored. See renderer.log and Preset Path. Captures rejected.')


def opened_capture_devices(log: str) -> list[str]:
    """Identify actual opened inputs (not enumerated/discovered device lists)."""
    devices = []
    for line in log.splitlines():
        match = re.search(r'Opened audio capture device .*?:\s*(.+)$', line,
                          re.IGNORECASE)
        if not match:
            match = re.search(r'Opened audio recording device\s+"([^"]+)"', line,
                              re.IGNORECASE)
        if match:
            devices.append(match.group(1).strip())
    return devices


def _pactl_list(kind: str) -> list[dict] | None:
    """Return PulseAudio/PipeWire-Pulse JSON, or None if unsupported."""
    if not shutil.which('pactl'):
        return None
    try:
        result = subprocess.run(['pactl', '-f', 'json', 'list', kind],
                                capture_output=True, text=True, check=False, timeout=5)
        if result.returncode != 0:
            return None
        data = json.loads(result.stdout)
        return data if isinstance(data, list) else None
    except (subprocess.TimeoutExpired, json.JSONDecodeError, OSError):
        return None


def _stream_for_pid(streams: list[dict], pid: int) -> dict | None:
    for stream in streams:
        properties = stream.get('properties') or stream.get('proplist') or {}
        if str(properties.get('application.process.id', '')) == str(pid):
            return stream
    return None


def route_reference_audio_monitor(renderer_pid: int, monitor: str | None,
                                  timeout: float = 7.0) -> dict | None:
    """Move only THIS renderer's Pulse recording stream to the sink monitor.

    A legacy SDL name can stay 'webcam' after moving the underlying Pulse
    source-output. Verify the actual PipeWire/Pulse stream source index.
    Never move other applications' capture streams by accident.
    """
    if not monitor:
        return None
    deadline = time.monotonic() + timeout
    last_error = None
    while time.monotonic() < deadline:
        sources = _pactl_list('sources')
        streams = _pactl_list('source-outputs')
        if sources is None or streams is None:
            return None
        target = next((src for src in sources if src.get('name') == monitor), None)
        if target is None:
            raise RuntimeError(f'playback monitor {monitor!r} is not exposed by pactl')
        stream = _stream_for_pid(streams, renderer_pid)
        if stream is None:
            time.sleep(.25)
            continue
        if str(stream.get('source')) == str(target['index']):
            print(f'[reference] confirmed Pulse capture route: {monitor}', flush=True)
            return {'verified': True, 'method': 'pactl source-output',
                    'monitor': monitor, 'stream_index': stream['index'],
                    'source_index': target['index']}
        result = subprocess.run(['pactl', 'move-source-output', str(stream['index']), monitor],
                                capture_output=True, text=True, check=False, timeout=5)
        if result.returncode != 0:
            last_error = result.stderr.strip()
        time.sleep(.3)
    raise RuntimeError('could not route the projectMSDL recording stream to the '
                       f'PipeWire playback monitor {monitor!r}; {last_error or "capture stream not found"}')


def ensure_reference_audio_monitor(window_id: int, log_path: Path,
                                   attempts: int = 10, *,
                                   renderer_pid: int | None = None,
                                   monitor: str | None = None,
                                   navigation: str = 'auto') -> dict:
    """Verify real recording stream routing; fallback to SDL device cycling."""
    if renderer_pid and monitor:
        routed = route_reference_audio_monitor(renderer_pid, monitor)
        if routed is not None:
            return routed
    devices = opened_capture_devices(log_text(log_path))
    if navigation == 'manual':
        # Never try Ctrl+I injection under GNOME Wayland. pactl route verification
        # above is authoritative; a webcam is not a valid fallback.
        if devices and 'monitor' in devices[-1].casefold():
            print(f'[reference] confirmed SDL playback monitor: {devices[-1]}', flush=True)
            return {'verified': True, 'method': 'SDL device log',
                    'opened_device': devices[-1], 'device_cycles': 0}
        raise RuntimeError('projectMSDL audio is not routed to a verified playback monitor. '
                           'Inspect pactl list source-outputs and set the recording stream '
                           'to the test-audio sink monitor. No Ctrl+I was injected.')
    for cycle in range(attempts + 1):
        if devices and 'monitor' in devices[-1].casefold():
            print(f'[reference] confirmed SDL playback monitor: {devices[-1]}', flush=True)
            return {'verified': True, 'method': 'SDL device log',
                    'opened_device': devices[-1], 'device_cycles': cycle}
        if cycle == attempts:
            break
        subprocess.run(['xdotool', 'key', '--clearmodifiers', '--window',
                        str(window_id), 'ctrl+i'], check=True, capture_output=True)
        time.sleep(.5)
        devices = opened_capture_devices(log_text(log_path))
    observed = devices[-1] if devices else '(none reported)'
    raise RuntimeError('projectMSDL is not confirmed to capture a playback monitor '
                       f'(last SDL device: {observed}). Try pactl list source-outputs '
                       'and pactl move-source-output, or select the monitor in pavucontrol. '
                       'No reference comparison will be produced.')


def default_playback_monitor() -> str | None:
    if not shutil.which('pactl'):
        return None
    result = subprocess.run(['pactl', 'get-default-sink'], capture_output=True,
                            text=True, check=False, timeout=4)
    sink = result.stdout.strip()
    return sink + '.monitor' if result.returncode == 0 and sink else None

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


def parse_frames(value: str) -> list[int]:
    try:
        frames = [int(part) for part in value.split(',')]
    except ValueError as ex:
        raise argparse.ArgumentTypeError('frames must be comma-separated integers') from ex
    if len(set(frames)) != len(frames) or any(not 1 <= frame <= 10000 for frame in frames):
        raise argparse.ArgumentTypeError('frames must be distinct integers in 1..10000')
    return sorted(frames)


def verify_venus_capture(log: str, frame: int, *, completed_frames: int | None = None) -> dict:
    expected = frame if completed_frames is None else completed_frames
    gpu = re.findall(r'^\[vk\] Selected GPU: (.+)$', log, re.MULTILINE)
    driver = re.findall(r'^\[vk\] Driver: (.+)$', log, re.MULTILINE)
    if (len(gpu) != 1 or not gpu[0].startswith('Virtio-GPU Venus (') or
            'llvmpipe' in gpu[0].lower() or len(driver) != 1 or not driver[0].startswith('venus (') or
            '[vk] Warning: using software Vulkan' in log):
        raise RuntimeError(f'expected hardware-backed Venus, got GPU {gpu} and driver {driver}')
    if '[capture] SDL video driver: wayland\n' not in log:
        raise RuntimeError('renderer did not confirm native Wayland')
    if '[capture] resized to ' in log:
        raise RuntimeError('window resized during replay; use a larger Wayland output or --headless')
    rows = re.findall(r'^\[runtime-audit\] frame=(\d+) completed=([01]) warp=([01]) '
                      r'composite=([01]) mesh=(\w+)$', log, re.MULTILINE)
    if (not 1 <= frame <= expected or
            [(int(row[0]), row[1]) for row in rows] != [(i, '1') for i in range(expected)] or
            f'[runtime-audit] complete frames={expected}\n' not in log):
        raise RuntimeError('one or more replay frames failed to render or present')
    if not re.search(rf'^\[present-probe\] captured frame={frame} size=1600x900 ', log, re.MULTILINE):
        raise RuntimeError('missing 1600x900 framebuffer readback at the requested frame')
    sample = rows[frame - 1]
    return {'gpu': gpu[0], 'driver': driver[0], 'warp': sample[2] == '1',
            'composite': sample[3] == '1', 'mesh': sample[4]}


def archive_projectm(source: Path, dest: Path, manifest: dict) -> None:
    reference = json.loads((source / 'manifest.json').read_text())
    for key in ('preset_sha256', 'audio_sha256'):
        if not manifest[key] or manifest[key] != reference.get(key):
            raise ValueError(f'archived projectM capture has a different {key}')
    if reference.get('renderer') != 'reference' or reference.get('status') != 'captured' or not reference.get('frames'):
        raise ValueError('expected a completed projectM reference capture')
    if not (reference.get('preset_verification', {}).get('verified') and
            reference.get('audio_verification', {}).get('verified')):
        raise ValueError('archived projectM capture needs verified preset selection and playback monitor')
    output = dest / 'projectm-archive'
    output.mkdir()
    for frame in reference['frames']:
        name = frame['file']
        if Path(name).name != name or digest(source / name) != frame['sha256']:
            raise ValueError(f'archived projectM frame failed hash validation: {name}')
        shutil.copy2(source / name, output / name)
    for name in ('manifest.json', 'renderer.log'):
        if (source / name).is_file():
            shutil.copy2(source / name, output / name)
    manifest['projectm_archive'] = {'source': str(source), 'path': output.name,
                                   'timebase': reference.get('timebase')}


@contextmanager
def capture_runtime():
    path = tempfile.mkdtemp(prefix='milkdrop-venus-')
    try:
        yield path
    finally:
        # Portal mounts can briefly outlive their private session bus.
        for _ in range(5):
            shutil.rmtree(path, ignore_errors=True)
            if not Path(path).exists():
                break
            time.sleep(0.1)
        else:
            print(f'[venus] temporary runtime still in use: {path}', file=sys.stderr)


@contextmanager
def headless_wayland(env: dict, runtime: str, log_path: Path):
    env.update(XDG_RUNTIME_DIR=runtime, WAYLAND_DISPLAY='milkdropvk-audit')
    command = ['dbus-run-session', '--', 'gnome-shell', '--wayland', '--headless',
               '--no-x11', '--virtual-monitor', '1920x1080',
               '--wayland-display', env['WAYLAND_DISPLAY']]
    with log_path.open('wb') as log:
        compositor = subprocess.Popen(command, start_new_session=True,
                                      stdout=log, stderr=subprocess.STDOUT,
                                      env={**env, 'GSETTINGS_BACKEND': 'memory',
                                           'GIO_USE_VFS': 'local', 'GVFS_DISABLE_FUSE': '1'})
    try:
        socket = Path(runtime) / env['WAYLAND_DISPLAY']
        deadline = time.monotonic() + 20
        while not socket.is_socket():
            if compositor.poll() is not None or time.monotonic() >= deadline:
                raise RuntimeError(f'Wayland compositor failed to start; see {log_path}')
            time.sleep(0.1)
        yield command
    finally:
        process_cleanup(compositor)


def capture_venus(args: argparse.Namespace) -> None:
    from PIL import Image

    preset = Path(args.preset).expanduser().resolve(strict=True)
    binary = Path(args.milkdropvk_bin).expanduser().resolve(strict=True)
    audio = Path(args.audio).expanduser().resolve(strict=True) if args.audio else None
    if not preset.is_file() or preset.suffix.lower() != '.milk':
        raise ValueError(f'expected a .milk preset: {preset}')
    if args.headless:
        require_tools('dbus-run-session', 'gnome-shell', x11=False)
    dest = Path(args.output).expanduser().resolve()
    dest.mkdir(parents=True, exist_ok=False)
    env = {key: value for key, value in os.environ.items()
           if not key.startswith(('MILKDROPVK_PRESENT_CAPTURE', 'MILKDROPVK_BLUR_CAPTURE'))}
    for key in ('MILKDROPVK_HDR', 'MILKDROPVK_FORCE_CPU_MESH', 'MILKDROPVK_PERF'):
        env.pop(key, None)
    env.update(SDL_VIDEODRIVER='wayland', SDL_AUDIODRIVER='dummy')
    if args.texture_path:
        env['MILKDROPVK_TEXTURE_DIR'] = str(Path(args.texture_path).expanduser().resolve(strict=True))
    manifest = {
        'schema_version': 1, 'renderer': 'MilkDropVK', 'sdl_videodriver': 'wayland',
        'timestamp_utc': datetime.now(timezone.utc).isoformat(),
        'preset': str(preset), 'preset_sha256': digest(preset),
        'audio': str(audio) if audio else None, 'audio_sha256': digest(audio) if audio else None,
        'audio_mode': 'WAV via AudioAnalyzer at 60 Hz' if audio else 'silence',
        'renderer_binary_sha256': digest(binary), 'capture_script_sha256': digest(Path(__file__)),
        'window_pixels': [1600, 900], 'mesh': args.mesh, 'fps': args.fps,
        'timebase': '(submitted frame - 1) / fps, fresh process per image',
        'environment': {key: env[key] for key in ('VK_DRIVER_FILES', 'VK_ICD_FILENAMES',
                        'MESA_VK_DEVICE_SELECT', 'MILKDROPVK_TEXTURE_DIR') if key in env},
        'frames': [],
    }
    try:
        with capture_runtime() as tmp:
            session = headless_wayland(env, tmp, dest / 'compositor.log') if args.headless else nullcontext()
            with session as command:
                if command:
                    manifest['compositor_command'] = command
                manifest['wayland_display'] = env.get('WAYLAND_DISPLAY', 'wayland-0')
                for frame in args.frames:
                    label = f'frame_{frame:05d}'
                    raw = Path(tmp) / f'{label}.ppm'
                    log_path = dest / f'{label}.log'
                    command = [str(binary), '--preset', str(preset), '--mesh', args.mesh,
                               '--fps', str(args.fps), '--audit-frames', str(frame)]
                    if audio:
                        command.extend(('--audit-audio', str(audio)))
                    run_env = {**env, 'MILKDROPVK_PRESENT_CAPTURE': '1',
                               'MILKDROPVK_PRESENT_CAPTURE_FRAME': str(frame),
                               'MILKDROPVK_PRESENT_CAPTURE_PATH': str(raw)}
                    try:
                        with log_path.open('wb') as log:
                            renderer = subprocess.Popen(command, start_new_session=True,
                                                        stdout=log, stderr=subprocess.STDOUT, env=run_env)
                            try:
                                if renderer.wait(timeout=max(45, frame / args.fps * 3 + 10)) != 0:
                                    raise RuntimeError('MilkDropVK exited with an error')
                            finally:
                                process_cleanup(renderer)
                        info = verify_venus_capture(log_text(log_path), frame)
                        image_path = dest / f'{label}.png'
                        with Image.open(raw) as image:
                            if image.size != (1600, 900) or image.mode != 'RGB':
                                raise RuntimeError('unexpected framebuffer dimensions or format')
                            image.save(image_path)
                    except (RuntimeError, OSError, subprocess.TimeoutExpired) as ex:
                        raise RuntimeError(f'{ex}; see {log_path}') from ex
                    manifest['frames'].append({**info, 'submitted_frame': frame,
                                               'simulation_seconds': (frame - 1) / args.fps,
                                               'file': image_path.name, 'sha256': digest(image_path),
                                               'ppm_sha256': digest(raw), 'log': log_path.name,
                                               'command': command})
                    print(f'[venus] {image_path} ({(frame - 1) / args.fps:.3f}s, {info["gpu"]})')
        if args.projectm_archive:
            archive_projectm(Path(args.projectm_archive).expanduser().resolve(strict=True), dest, manifest)
        manifest['status'] = 'captured'
    except (RuntimeError, ValueError, OSError) as ex:
        manifest.update(status='error', error=str(ex))
        raise
    finally:
        (dest / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')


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
    open_probe = None
    try:
        with tempfile.TemporaryDirectory(prefix='milkdrop-preset-') as tmp:
            only_preset = Path(tmp) / 'presets'
            only_preset.mkdir()
            # A REAL regular file: older/newer projectM scanners can ignore
            # symlinks in preset folders. Copy instead of linking.
            staged_preset = only_preset / preset.name
            shutil.copy2(preset, staged_preset)
            if digest(staged_preset) != manifest['preset_sha256']:
                raise RuntimeError('staged reference preset hash mismatch')
            if args.renderer == 'reference' and getattr(args, 'projectm_backend', 'legacy') == 'legacy':
                open_probe = LinuxPresetOpenProbe(staged_preset)
            env = os.environ.copy()
            env['SDL_VIDEODRIVER'] = 'x11'
            if args.renderer == 'reference':
                # Isolate projectMSDL's config from the user's daily settings.
                conf_home = dest / '.projectm-config'
                backend = getattr(args, 'projectm_backend', 'legacy')
                manifest['projectm_backend'] = backend
                if backend == 'legacy':
                    # 3.1.x uses HOME/.projectM/config.inp, not XDG_CONFIG_HOME.
                    # Preserve access to any X11 authority cookie in the real home.
                    old_home = Path(env['HOME'])
                    if not env.get('XAUTHORITY') and (old_home / '.Xauthority').exists():
                        env['XAUTHORITY'] = str(old_home / '.Xauthority')
                    env['HOME'] = str(conf_home)
                    conf_home.mkdir(parents=True, exist_ok=True)
                    path = legacy_reference_config(conf_home, only_preset, args)
                    command = [args.projectm_bin]
                else:
                    path = reference_config(conf_home, only_preset, args)
                    env['XDG_CONFIG_HOME'] = str(conf_home)
                    command = [args.projectm_bin, '--presetPath', str(only_preset)]
                    if args.texture_path:
                        command += ['--texturePath', str(Path(args.texture_path).expanduser().resolve())]
                # Favor PipeWire/PulseAudio monitor, but NEVER assume it worked:
                # inspect the actual opened capture device after startup.
                monitor = default_playback_monitor()
                if monitor:
                    env['PULSE_SOURCE'] = monitor
                env['SDL_AUDIODRIVER'] = 'pulseaudio'
                manifest['requested_playback_monitor'] = monitor
                executable = shutil.which(args.projectm_bin)
                manifest['renderer_binary_sha256'] = digest(Path(executable)) if executable else None
                manifest['projectm_config_path'] = str(path)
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
            manifest['initial_window_pixels'] = list(size)
            if args.renderer == 'reference':
                manifest['window_resize'] = ensure_reference_window_size(
                    wid, args.width, args.height)
            elif verify_window_size(wid, args.width, args.height) != (args.width, args.height):
                raise RuntimeError(f'{args.renderer} window client size {size} != requested '
                                   f'{(args.width, args.height)}; MilkDropVK is not auto-resized')
            size = verify_window_size(wid, args.width, args.height)
            if size != (args.width, args.height):
                raise RuntimeError(f'{args.renderer} window size changed to {size} during setup; '
                                   f'expected {(args.width, args.height)}')
            manifest['actual_window_pixels'] = list(size)
            print(f'[{args.renderer}] window {wid}: {size}, {manifest["window_title"]!r}', flush=True)
            time.sleep(args.warmup)
            size = verify_window_size(wid, args.width, args.height)
            if size != (args.width, args.height):
                raise RuntimeError(f'{args.renderer} window size changed to {size} during warmup; '
                                   f'expected {(args.width, args.height)}')
            manifest['window_title_after_warmup'] = window_title(wid)
            if args.renderer == 'reference':
                # Ensure the reference is *actually* the target .milk, then
                # ensure its audio source is the playback monitor, not webcam.
                log_handle.flush()
                manifest['preset_verification'] = ensure_reference_preset(
                    wid, dest / 'renderer.log', preset, path, backend, open_probe,
                    navigation=getattr(args, 'reference_navigation', 'auto'))
                manifest['audio_verification'] = ensure_reference_audio_monitor(
                    wid, dest / 'renderer.log', renderer_pid=app_proc.pid,
                    monitor=monitor,
                    navigation=getattr(args, 'reference_navigation', 'auto'))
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
                measured = window_size(wid)
                if measured != (args.width, args.height):
                    raise RuntimeError(f'{args.renderer} resized to {measured} during audio playback '
                                       f'(expected {(args.width, args.height)})')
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
        if open_probe is not None:
            open_probe.close()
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
    p.add_argument('--projectm-backend', choices=('legacy', 'modern'), default='legacy',
                   help='legacy=projectM 3.x ~/.projectM/config.inp (Manjaro projectm-sdl); '
                        'modern=projectM 4 / projectMSDL.properties')
    p.add_argument('--reference-navigation', choices=('auto', 'manual'), default='auto',
                   help='manual: use a real N keypress in projectMSDL (recommended on GNOME '
                        'Wayland); no synthetic keyboard events; prompts in the terminal. '
                        'auto: try xdotool injection.')
    p.add_argument('--milkdropvk-bin', default='./build/milkdropvk')
    p.add_argument('--texture-path', default=None)


def main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='action', required=True)
    audio_parser = sub.add_parser('audio', help='make deterministic PCM test audio')
    audio_parser.add_argument('--output', default='reports/fidelity/reference-audio.wav')
    audio_parser.add_argument('--duration', type=float, default=24.0)
    venus = sub.add_parser('venus', help='capture exact frames from hardware-backed Venus on Wayland')
    venus.add_argument('--preset', required=True)
    venus.add_argument('--output', required=True)
    venus.add_argument('--frames', type=parse_frames, default=[121, 301], help='1-based, comma-separated')
    venus.add_argument('--fps', type=int, default=60)
    venus.add_argument('--mesh', default='64x48')
    venus.add_argument('--audio', help='stereo PCM16 WAV; silence if omitted')
    venus.add_argument('--headless', action='store_true', help='start a private GNOME Wayland compositor')
    venus.add_argument('--milkdropvk-bin', default='./build/milkdropvk')
    venus.add_argument('--texture-path')
    venus.add_argument('--projectm-archive', help='include completed projectM captures with matching preset and WAV hashes')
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
    if not re.fullmatch(r'\d+x\d+', args.mesh):
        parser.error('--mesh must have COLSxROWS syntax')
    if args.action == 'venus':
        capture_venus(args)
        return
    if args.width < 100 or args.height < 100:
        parser.error('--width and --height must be >=100')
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
