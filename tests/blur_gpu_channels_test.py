#!/usr/bin/env python3
"""Channel-selective GPU blur comparison regressions; no Vulkan device needed."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
from blur_gpu_compare import parse_channels, channel_compare

SCRIPT = Path(__file__).resolve().parents[1] / 'scripts' / 'blur_gpu_compare.py'


class TestBlurGpuChannels(unittest.TestCase):
    @staticmethod
    def make_ppm(path: Path, pixels: bytes, width=2, height=2):
        path.write_bytes(f'P6\n{width} {height}\n255\n'.encode() + pixels)

    def test_parser(self):
        self.assertEqual(parse_channels('rgb'), (0, 1, 2))
        self.assertEqual(parse_channels('b,r'), (2, 0))
        self.assertEqual(parse_channels('g'), (1,))
        for bad in ['', 'rgr', 'rgba', 'a', 'r:r', 'red']:
            with self.assertRaises(ValueError, msg=bad):
                parse_channels(bad)

    def test_exact_red_isolation_and_tolerance(self):
        with tempfile.TemporaryDirectory() as temp:
            a,b = Path(temp)/'a.ppm', Path(temp)/'b.ppm'
            pixels = bytes([80,60,40] * 4)
            changed = bytearray(pixels)
            changed[0] = 100
            changed[4] = 61       # permitted one-LSB green noise
            self.make_ppm(a, pixels)
            self.make_ppm(b, bytes(changed))
            metrics = channel_compare(a,b,tolerance_8bit=1)
            self.assertEqual(metrics['changed_pixels_by_channel'], (1,0,0))
            cli = [sys.executable, str(SCRIPT), str(a), str(b),
                   '--expect-only-channels', 'r']
            result = subprocess.run(cli, text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stdout+result.stderr)
            self.assertIn('CHANNELS changed_pixels_r,g,b=1,0,0', result.stdout)
            strict = subprocess.run(cli+['--channel-tolerance-8bit','0'], capture_output=True)
            self.assertEqual(strict.returncode, 1)
            changed[4] = 70
            self.make_ppm(b, bytes(changed))
            self.assertEqual(subprocess.run(cli, capture_output=True).returncode, 1)

    def test_all_three_channels_and_invalid_mixed_ranges(self):
        with tempfile.TemporaryDirectory() as temp:
            a,b = Path(temp)/'a.ppm',Path(temp)/'b.ppm'
            self.make_ppm(a, bytes([30,40,50]*4))
            self.make_ppm(b, bytes([60,80,100]*4))
            cmd = [sys.executable, str(SCRIPT), str(a), str(b)]
            self.assertEqual(subprocess.run(cmd+['--expect-channels-changed','rgb'],capture_output=True).returncode,0)
            self.assertEqual(subprocess.run(cmd+['--expect-only-channels','r'],capture_output=True).returncode,1)
            self.assertNotEqual(subprocess.run(cmd+['--expect-only-channels','r',
                       '--decoded-reference-range','0,1',
                       '--decoded-candidate-range','0,0.5'],capture_output=True).returncode,0)
            self.assertNotEqual(subprocess.run(cmd+['--expect-channels-changed','rr'],capture_output=True).returncode,0)
            self.assertNotEqual(subprocess.run(cmd+['--expect-identical','--expect-only-channels','r'],capture_output=True).returncode,0)
            self.assertNotEqual(subprocess.run(cmd+['--channel-tolerance-8bit','300'],capture_output=True).returncode,0)

    def test_reject_mismatched_dimensions(self):
        with tempfile.TemporaryDirectory() as temp:
            a,b = Path(temp)/'a.ppm',Path(temp)/'b.ppm'
            self.make_ppm(a, bytes([10,20,30]*4))
            self.make_ppm(b, bytes([10,20,30]*2),width=2,height=1)
            with self.assertRaisesRegex(ValueError,'dimensions'):
                channel_compare(a,b)


if __name__ == '__main__':
    unittest.main()
