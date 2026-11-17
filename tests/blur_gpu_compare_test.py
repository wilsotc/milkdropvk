#!/usr/bin/env python3
"""Pure Python tests for the GPU blur capture analyzer; no Vulkan required."""
from pathlib import Path
import sys
import tempfile
import subprocess
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
from blur_gpu_compare import read_ppm, compare


class TestBlurGpuCompare(unittest.TestCase):
    def ppm(self, path, w, h, rgb):
        path.write_bytes(f'P6\n{w} {h}\n255\n'.encode('ascii') + bytes(rgb))

    def test_identical_and_changed(self):
        with tempfile.TemporaryDirectory() as d:
            a,b = Path(d)/'a.ppm',Path(d)/'b.ppm'
            original = [0,0,0, 255,100,50, 5,5,5, 0,0,0]
            self.ppm(a,2,2,original)
            self.ppm(b,2,2,original)
            equal=compare(a,b)
            self.assertEqual((equal['changed_pixels'],equal['mean_rgb_delta_8bit']), (0,0))
            changed=original.copy()
            changed[3]=0
            changed[6]=15
            self.ppm(b,2,2,changed)
            result=compare(a,b)
            self.assertEqual(result['changed_pixels'],2)
            self.assertEqual(result['changed_fraction'],0.5)
            self.assertAlmostEqual(result['mean_rgb_delta_8bit'],265/12)
            self.assertEqual(result['max_channel_delta_8bit'],255)

    def test_cli_enforces_paired_invariant(self):
        with tempfile.TemporaryDirectory() as d:
            a, b = Path(d)/'a.ppm', Path(d)/'b.ppm'
            self.ppm(a,2,1,[0,0,0, 50,50,50])
            self.ppm(b,2,1,[0,0,0, 50,50,50])
            exe=[sys.executable, str(Path(__file__).resolve().parents[1] / 'scripts' / 'blur_gpu_compare.py'), str(a), str(b)]
            self.assertEqual(subprocess.run(exe+['--expect-identical'],capture_output=True).returncode,0)
            self.assertNotEqual(subprocess.run(exe+['--expect-difference'],capture_output=True).returncode,0)
            self.ppm(b,2,1,[0,0,0, 100,50,50])
            self.assertNotEqual(subprocess.run(exe+['--expect-identical'],capture_output=True).returncode,0)
            self.assertEqual(subprocess.run(exe+['--expect-difference'],capture_output=True).returncode,0)

    def test_refuse_bad_images(self):
        with tempfile.TemporaryDirectory() as d:
            a,b = Path(d)/'a.ppm',Path(d)/'b.ppm'
            a.write_bytes(b'P3\n2 2\n255\n')
            with self.assertRaisesRegex(ValueError,'P6'): read_ppm(a)
            self.ppm(a,2,2,[0,0,0])
            with self.assertRaisesRegex(ValueError,'payload'): read_ppm(a)
            self.ppm(a,2,2,[0]*12)
            self.ppm(b,1,2,[0]*6)
            with self.assertRaisesRegex(ValueError,'dimensions'): compare(a,b)

if __name__=='__main__': unittest.main()
