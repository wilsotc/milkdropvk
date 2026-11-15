#!/usr/bin/env python3
"""No display/renderer/audio-device needed to exercise fidelity data pipeline."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
import wave

SCRIPTS = Path(__file__).resolve().parents[1] / 'scripts'
sys.path.insert(0, str(SCRIPTS))

from fidelity_capture import case_slug, digest, parse_times, write_audio, suite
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
