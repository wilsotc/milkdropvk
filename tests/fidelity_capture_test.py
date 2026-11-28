#!/usr/bin/env python3
"""No display/renderer/audio-device needed to exercise fidelity data pipeline."""
import argparse
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch, Mock
import wave

SCRIPTS = Path(__file__).resolve().parents[1] / 'scripts'
sys.path.insert(0, str(SCRIPTS))

from fidelity_capture import (archive_projectm, case_slug, digest, ensure_reference_window_size, parse_frames,
                              parse_times, suite, verify_venus_capture, write_audio)
from fidelity_compare import compare_pair, suite_index, descriptors


class FidelityCaptureTests(unittest.TestCase):
    def test_wav_is_deterministic(self):
        with tempfile.TemporaryDirectory() as d:
            a, b = Path(d) / 'a.wav', Path(d) / 'b.wav'
            write_audio(a, 1.0, 8000)
            write_audio(b, 1.0, 8000)
            self.assertEqual(digest(a), digest(b))
            with wave.open(str(a), 'rb') as w:
                self.assertEqual((w.getnchannels(), w.getframerate(), w.getsampwidth()), (2, 8000, 2))
                self.assertEqual(w.getnframes(), 8000)

    def test_capture_schedule_validation(self):
        self.assertEqual(parse_times('10,2.5,5'), [2.5, 5.0, 10.0])
        with self.assertRaises(Exception):
            parse_times('-1,3')
        with self.assertRaises(Exception):
            parse_times('1,1')
        self.assertEqual(case_slug(Path('Aderrasi - Contortion (Escher Tunnel Mix).milk')),
                         case_slug(Path('Aderrasi - Contortion (Escher Tunnel Mix).milk')))

    def test_venus_capture_requires_hardware_wayland_and_complete_frames(self):
        self.assertEqual(parse_frames('301,121'), [121, 301])
        for invalid in ('0', '121,121', '10001'):
            with self.assertRaises(argparse.ArgumentTypeError):
                parse_frames(invalid)
        log = ('[capture] SDL video driver: wayland\n'
               '[vk] Selected GPU: Virtio-GPU Venus (Radeon)\n'
               '[vk] Driver: venus (Mesa 26), raw version 0\n'
               '[runtime-audit] frame=0 completed=1 warp=1 composite=0 mesh=gpu\n'
               '[runtime-audit] frame=1 completed=1 warp=1 composite=0 mesh=gpu\n'
               '[runtime-audit] complete frames=2\n'
               '[present-probe] captured frame=2 size=1600x900 path=frame.ppm\n')
        info = verify_venus_capture(log, 2)
        self.assertTrue(info['warp'])
        self.assertFalse(info['composite'])
        for old, new in (('Virtio-GPU Venus (Radeon)', 'llvmpipe (LLVM)'),
                         ('wayland', 'x11'), ('completed=1', 'completed=0'),
                         ('size=1600x900', 'size=1600x831'), ('captured frame=2', 'captured frame=1')):
            with self.subTest(old=old), self.assertRaises(RuntimeError):
                verify_venus_capture(log.replace(old, new), 2)
        with self.assertRaisesRegex(RuntimeError, 'window resized'):
            verify_venus_capture(log + '[capture] resized to 1600x831\n', 2)

    def test_archived_projectm_requires_confirmed_inputs(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = root / 'reference'
            source.mkdir()
            frame = source / 'frame.png'
            frame.write_bytes(b'frame data')
            inputs = {'preset_sha256': 'preset', 'audio_sha256': 'wav'}
            reference = {**inputs, 'renderer': 'reference', 'status': 'captured',
                         'frames': [{'file': frame.name, 'sha256': digest(frame)}]}
            ref_manifest = source / 'manifest.json'
            ref_manifest.write_text(json.dumps(reference))
            with self.assertRaisesRegex(ValueError, 'verified preset selection and playback monitor'):
                archive_projectm(source, root, inputs)
            reference.update(preset_verification={'verified': True}, audio_verification={'verified': True})
            ref_manifest.write_text(json.dumps(reference))
            archive_projectm(source, root, inputs)
            self.assertEqual(digest(root / 'projectm-archive' / frame.name), digest(frame))

    def test_compare_images_and_reject_mismatched_audio(self):
        from PIL import Image
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            ref, cand = root / 'reference', root / 'candidate'
            ref.mkdir(); cand.mkdir()
            fields = {'status': 'captured', 'preset': '/tmp/demo.milk', 'preset_sha256': 'same',
                      'audio_sha256': 'same', 'window_pixels': [16, 9], 'mesh': '64x48', 'fps': 60,
                      'frames': [{'requested_seconds': 2, 'captured_seconds': 2.02, 'file': 'frame_002.png'}]}
            (ref / 'manifest.json').write_text(json.dumps(fields))
            (cand / 'manifest.json').write_text(json.dumps(fields))
            Image.new('RGB', (16, 9), (8, 45, 90)).save(ref / 'frame_002.png')
            Image.new('RGB', (16, 9), (8, 45, 90)).save(cand / 'frame_002.png')
            report = compare_pair(ref, cand, root / 'comparison')
            self.assertEqual(report['average_mae'], 0)
            self.assertTrue((root / 'comparison' / 'index.html').exists())
            suite_index(root)
            self.assertTrue((root / 'index.html').exists())
            fields['audio_sha256'] = 'different'
            (cand / 'manifest.json').write_text(json.dumps(fields))
            with self.assertRaisesRegex(ValueError, 'audio_sha256 mismatch'):
                compare_pair(ref, cand, root / 'comparison')


    def test_radial_descriptors_find_dark_tunnel_center(self):
        from PIL import Image, ImageDraw
        ring = Image.new('RGB', (160, 90), 'black')
        draw = ImageDraw.Draw(ring)
        draw.ellipse((29, 7, 131, 83), outline=(255, 255, 255), width=12)
        filled = Image.new('RGB', (160, 90), 'black')
        ImageDraw.Draw(filled).ellipse((29, 7, 131, 83), fill=(255, 255, 255))
        tunnel = descriptors(ring)
        oval = descriptors(filled)
        self.assertLess(tunnel['center_to_outer_luma_ratio'], .2)
        self.assertGreater(oval['center_to_outer_luma_ratio'], .9)
        self.assertGreater(oval['center_luma'], tunnel['center_luma'])

    def test_reference_accepts_existing_exact_size_without_resizing(self):
        with patch('fidelity_capture.window_size', return_value=(1600, 900)), \
             patch('fidelity_capture.subprocess.run') as run, \
             patch('fidelity_capture.time.sleep'):
            info = ensure_reference_window_size(123, 1600, 900)
        self.assertEqual(info['final'], [1600, 900])
        self.assertFalse(info['attempted_resize'])
        run.assert_not_called()

    def test_reference_recovers_512_window_with_xdotool(self):
        size = [512, 512]
        commands = []

        def run(command, **kwargs):
            commands.append(command)
            if command[1] == 'windowsize':
                size[:] = [int(command[3]), int(command[4])]
            return Mock(returncode=0, stderr='')

        with patch('fidelity_capture.window_size', side_effect=lambda wid: tuple(size)), \
             patch('fidelity_capture.subprocess.run', side_effect=run), \
             patch('fidelity_capture.time.sleep'):
            info = ensure_reference_window_size(123, 1600, 900)
        self.assertEqual(info['initial'], [512, 512])
        self.assertEqual(info['final'], [1600, 900])
        self.assertIn(['xdotool', 'windowsize', '123', '1600', '900'], commands)
        self.assertIn(['xdotool', 'windowstate', '--remove', 'FULLSCREEN', '123'], commands)

    def test_reference_refuses_compositor_ignored_resize(self):
        with patch('fidelity_capture.window_size', return_value=(512, 512)), \
             patch('fidelity_capture.subprocess.run', return_value=Mock(returncode=0, stderr='')), \
             patch('fidelity_capture.time.sleep'), \
             patch('fidelity_capture.time.monotonic', side_effect=[0, 0, 1, 2, 3]):
            with self.assertRaisesRegex(RuntimeError, 'window remained'):
                ensure_reference_window_size(123, 1600, 900, timeout=1)

    def test_dimension_mismatch_fails(self):
        from PIL import Image
        from compare_preset_frames import compare
        with tempfile.TemporaryDirectory() as d:
            r = Path(d)
            Image.new('RGB', (16, 9)).save(r / 'a.png')
            Image.new('RGB', (12, 9)).save(r / 'b.png')
            with self.assertRaises(SystemExit):
                compare(r / 'a.png', r / 'b.png', r / 'out.png', r / 'out.json')


if __name__ == '__main__':
    unittest.main()


class ProjectMReferenceValidationTests(unittest.TestCase):
    def test_legacy_settings_use_real_projectm_3_config_path(self):
        import argparse
        from fidelity_capture import legacy_reference_config
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            args = argparse.Namespace(width=1600, height=900, fps=60, mesh='64x48')
            path = legacy_reference_config(root, root / 'presets', args)
            self.assertEqual(path, root / '.projectM/config.inp')
            body = path.read_text()
            self.assertIn(f'Preset Path = {root / "presets"}', body)
            self.assertIn('Mesh X = 64', body)
            self.assertIn('Window Width = 1600', body)
            self.assertNotIn('projectM.presetPath', body)

    def test_reject_uploaded_reference_logo_and_webcam(self):
        from fidelity_capture import (reference_preset_verified, opened_capture_devices,
                                      ensure_reference_preset)
        sample = ('INFO: GL_VERSION: OpenGL ES 3.2 Mesa 26.2.4-arch1.1\n'
                  'INFO: created ~/.projectM/config.inp successfully\n'
                  '[projectM] config file: /home/chris/.projectM/config.inp\n'
                  'INFO: Using config from /home/chris/.projectM/config.inp\n'
                  'INFO: Opened audio capture device index=0 devId=2: '
                  'HD Pro Webcam C920 Analog Stereo\n')
        preset = Path("/tmp/Aderrasi - Contortion (Escher's Tunnel Mix).milk")
        self.assertFalse(reference_preset_verified(sample, 'projectM Visualizer', preset))
        self.assertEqual(opened_capture_devices(sample), ['HD Pro Webcam C920 Analog Stereo'])
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            logfile = root / 'renderer.log'
            logfile.write_text(sample)
            with self.assertRaisesRegex(RuntimeError, 'ignored isolated config'):
                ensure_reference_preset(1, logfile, preset,
                                        root / '.projectM/config.inp', 'legacy')

    def test_accept_verified_preset_and_actual_monitor_device(self):
        from fidelity_capture import (ensure_reference_preset, ensure_reference_audio_monitor)
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            config = root / '.projectM/config.inp'
            preset = Path('/tmp/Contortion Example.milk')
            logfile = root / 'renderer.log'
            logfile.write_text(f'[projectM] config file: {config}\n'
                               f'[PresetFactory] url is {preset}\n'
                               'INFO: Opened audio capture device index=1 devId=4: '
                               'Monitor of Built-in Audio Analog Stereo\n')
            with patch('fidelity_capture.window_title', return_value='projectM Visualizer'):
                verified = ensure_reference_preset(111, logfile, preset, config, 'legacy')
            self.assertTrue(verified['verified'])
            monitor = ensure_reference_audio_monitor(111, logfile)
            self.assertEqual(monitor['device_cycles'], 0)

    def test_webcam_rejected_if_monitor_cannot_be_selected(self):
        from fidelity_capture import ensure_reference_audio_monitor
        with tempfile.TemporaryDirectory() as d:
            logfile = Path(d) / 'renderer.log'
            logfile.write_text('Opened audio capture device index=0 devId=2: Webcam Microphone\n')
            with patch('fidelity_capture.subprocess.run') as run, \
                 patch('fidelity_capture.time.sleep'):
                with self.assertRaisesRegex(RuntimeError, 'not confirmed'):
                    ensure_reference_audio_monitor(123, logfile, attempts=2)
            self.assertEqual(run.call_count, 2)

class LegacyPresetAndRoutingTests(unittest.TestCase):
    def test_linux_probe_observes_real_file_open_only(self):
        from fidelity_capture import LinuxPresetOpenProbe
        with tempfile.TemporaryDirectory() as tmp:
            file = Path(tmp) / 'real-preset.milk'
            file.write_text('[preset00]\nzoom=1\n')
            probe = LinuxPresetOpenProbe(file)
            try:
                self.assertEqual(probe.take_open_events(), 0)
                with file.open('rb') as stream:
                    self.assertTrue(stream.read(1))
                self.assertTrue(probe.wait_for_open(.3))
                self.assertFalse(probe.wait_for_open(.05))
            finally:
                probe.close()

    def test_legacy_forced_next_accepted_after_real_open(self):
        from fidelity_capture import LinuxPresetOpenProbe, ensure_reference_preset
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            file = root / 'single.milk'
            file.write_text('[preset00]\n')
            config = root / '.projectM/config.inp'
            logfile = root / 'renderer.log'
            logfile.write_text(f'[projectM] config file: {config}\n'
                               'INFO: Opened audio capture device: webcam\n')
            probe = LinuxPresetOpenProbe(file)

            def keypress(command, **kwargs):
                if command[:2] == ['xdotool', 'key']:
                    file.open('rb').close()
                return Mock(returncode=0)
            try:
                with patch('fidelity_capture.window_title', return_value='projectM Visualizer'), \
                     patch('fidelity_capture.subprocess.run', side_effect=keypress):
                    verified = ensure_reference_preset(111, logfile, file, config, 'legacy', probe)
                self.assertTrue(verified['verified'])
                self.assertIn('inotify', verified['method'])
            finally:
                probe.close()

    def test_pulse_route_only_changes_own_process_stream(self):
        from fidelity_capture import route_reference_audio_monitor
        monitor = 'alsa_output.1.monitor'
        sources = [{'index': 9, 'name': monitor}, {'index': 5, 'name': 'webcam'}]
        move_done = [False]
        commands = []

        def pactl_list(kind):
            if kind == 'sources':
                return sources
            return [
                {'index': 42, 'source': 5,
                 'properties': {'application.process.id': '999'}},
                {'index': 7, 'source': 9 if move_done[0] else 5,
                 'properties': {'application.process.id': '123'}},
            ]

        def run(cmd, **kwargs):
            commands.append(cmd)
            if cmd[:2] == ['pactl', 'move-source-output']:
                move_done[0] = True
            return Mock(returncode=0, stderr='')

        with patch('fidelity_capture._pactl_list', side_effect=pactl_list), \
             patch('fidelity_capture.subprocess.run', side_effect=run), \
             patch('fidelity_capture.time.sleep'):
            result = route_reference_audio_monitor(123, monitor)
        self.assertTrue(result['verified'])
        self.assertEqual(commands, [['pactl', 'move-source-output', '7', monitor]])

    def test_does_not_route_unrelated_capture_stream(self):
        from fidelity_capture import _stream_for_pid
        streams = [{'index': 42, 'properties': {'application.process.id': '999'}}]
        self.assertIsNone(_stream_for_pid(streams, 123))


class ManualReferenceNavigationTests(unittest.TestCase):
    def test_manual_key_avoids_all_synthetic_key_commands(self):
        from fidelity_capture import LinuxPresetOpenProbe, ensure_reference_preset
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            file = root / 'single.milk'
            file.write_text('[preset00]\nzoom=1\n')
            config = root / '.projectM/config.inp'
            log = root / 'renderer.log'
            log.write_text(f'[projectM] config file: {config}\n')
            probe = LinuxPresetOpenProbe(file)
            def human_confirmation(prompt):
                file.open('rb').close()
                return 'YES'
            try:
                with patch('fidelity_capture.sys.stdin.isatty', return_value=True), \
                     patch('builtins.input', side_effect=human_confirmation), \
                     patch('fidelity_capture.window_title', return_value='projectM Visualizer'), \
                     patch('fidelity_capture.subprocess.run') as run:
                    result = ensure_reference_preset(7, log, file, config, 'legacy', probe,
                                                     navigation='manual')
                self.assertTrue(result['verified'])
                self.assertTrue(result['human_confirmed'])
                run.assert_not_called()
            finally:
                probe.close()

    def test_manual_accepts_preset_loaded_during_startup(self):
        from fidelity_capture import LinuxPresetOpenProbe, ensure_reference_preset
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            file = root / 'single.milk'
            file.write_text('[preset00]\nzoom=1\n')
            config = root / '.projectM/config.inp'
            log = root / 'renderer.log'
            log.write_text(f'[projectM] config file: {config}\n')
            probe = LinuxPresetOpenProbe(file)
            try:
                # Renderer already loaded the singleton before F3 confirmation.
                file.open('rb').close()
                with patch('fidelity_capture.sys.stdin.isatty', return_value=True), \
                     patch('builtins.input', return_value='YES'), \
                     patch('fidelity_capture.window_title', return_value='projectM Visualizer'), \
                     patch('fidelity_capture.subprocess.run') as run:
                    result = ensure_reference_preset(7, log, file, config, 'legacy', probe,
                                                     navigation='manual')
                self.assertTrue(result['verified'])
                self.assertTrue(result['human_confirmed'])
                self.assertGreater(result['startup_open_events'], 0)
                self.assertEqual(result['selection_open_events'], 0)
                self.assertIn('startup', result['method'])
                run.assert_not_called()
            finally:
                probe.close()

    def test_manual_rejects_declined_confirmation_even_if_startup_opened(self):
        from fidelity_capture import LinuxPresetOpenProbe, ensure_reference_preset
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            file = root / 'single.milk'
            file.write_text('[preset00]\n')
            config = root / '.projectM/config.inp'
            log = root / 'renderer.log'
            log.write_text(f'[projectM] config file: {config}\n')
            probe = LinuxPresetOpenProbe(file)
            try:
                file.open('rb').close()
                with patch('fidelity_capture.sys.stdin.isatty', return_value=True), \
                     patch('builtins.input', return_value='NO'), \
                     patch('fidelity_capture.window_title', return_value='projectM Visualizer'), \
                     patch('fidelity_capture.subprocess.run') as run:
                    with self.assertRaisesRegex(RuntimeError, 'declined'):
                        ensure_reference_preset(7, log, file, config, 'legacy', probe,
                                                navigation='manual')
                run.assert_not_called()
            finally:
                probe.close()

    def test_manual_mode_never_approves_missing_preset_open(self):
        from fidelity_capture import LinuxPresetOpenProbe, ensure_reference_preset
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            file = root / 'single.milk'
            file.write_text('[preset00]\n')
            config = root / '.projectM/config.inp'
            log = root / 'renderer.log'
            log.write_text(f'[projectM] config file: {config}\n')
            probe = LinuxPresetOpenProbe(file)
            try:
                with patch('fidelity_capture.sys.stdin.isatty', return_value=True), \
                     patch('builtins.input', return_value='YES'), \
                     patch('fidelity_capture.window_title', return_value='projectM Visualizer'), \
                     patch.object(probe, 'wait_for_open', return_value=False), \
                     patch('fidelity_capture.subprocess.run') as run:
                    with self.assertRaisesRegex(RuntimeError, 'no file-open event'):
                        ensure_reference_preset(7, log, file, config, 'legacy', probe,
                                                navigation='manual')
                run.assert_not_called()
            finally:
                probe.close()

    def test_manual_mode_refuses_audio_key_injection(self):
        from fidelity_capture import ensure_reference_audio_monitor
        with tempfile.TemporaryDirectory() as d:
            log = Path(d) / 'renderer.log'
            log.write_text('Opened audio capture device index=0 devId=2: Webcam\n')
            with patch('fidelity_capture.subprocess.run') as run:
                with self.assertRaisesRegex(RuntimeError, 'not routed to a verified'):
                    ensure_reference_audio_monitor(7, log, navigation='manual')
            run.assert_not_called()

    def test_manual_mode_requires_terminal(self):
        from fidelity_capture import LinuxPresetOpenProbe, ensure_reference_preset
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            file = root / 'single.milk'
            file.write_text('[preset00]\n')
            config = root / '.projectM/config.inp'
            log = root / 'renderer.log'
            log.write_text(f'[projectM] config file: {config}\n')
            probe = LinuxPresetOpenProbe(file)
            try:
                with patch('fidelity_capture.sys.stdin.isatty', return_value=False), \
                     patch('fidelity_capture.window_title', return_value='projectM Visualizer'):
                    with self.assertRaisesRegex(RuntimeError, 'interactive terminal'):
                        ensure_reference_preset(7, log, file, config, 'legacy', probe,
                                                navigation='manual')
            finally:
                probe.close()
