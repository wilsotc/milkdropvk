#!/usr/bin/env python3
"""Tests for directional and spatial GPU blur-image comparisons (no Vulkan)."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
from blur_gpu_compare import spatial_compare, parse_region


SCRIPT = str(Path(__file__).resolve().parents[1] / 'scripts' / 'blur_gpu_compare.py')


class TestSpatialBlurComparison(unittest.TestCase):
    @staticmethod
    def write_ppm(path, width, height, image):
        path.write_bytes(f'P6\n{width} {height}\n255\n'.encode('ascii') + bytes(image))

    def test_spatial_bins_and_bbox(self):
        with tempfile.TemporaryDirectory() as directory:
            a, b = Path(directory)/'ref.ppm', Path(directory)/'candidate.ppm'
            w = h = 6
            reference = [100] * (w * h * 3)
            candidate = reference.copy()
            def change(x, y, amount):
                candidate[(y * w + x) * 3] += amount
            change(0, 0, -10)  # upper left, darker
            change(4, 4, -20)  # bottom right, darker
            change(5, 0, +5)   # upper right, undesired brightening
            self.write_ppm(a, w, h, reference)
            self.write_ppm(b, w, h, candidate)
            report = spatial_compare(a, b, region=(0, 0, 1/3, 1))
            self.assertEqual(report['bbox'], (0, 0, 5, 4))
            self.assertEqual(report['changed_pixels'], 3)
            self.assertEqual(report['region_changed_pixels'], 1)
            self.assertEqual(report['region_darker_pixels'], 1)
            self.assertEqual(report['change_bins_3x3'],
                             (1, 0, 1, 0, 0, 0, 0, 0, 1))
            self.assertEqual(report['darker_pixels'], 2)
            self.assertEqual(report['brighter_pixels'], 1)
            self.assertEqual(report['total_darkening_8bit'], 30)
            self.assertEqual(report['total_brightening_8bit'], 5)
            self.assertEqual(spatial_compare(a, a)['bbox'], None)
            self.assertEqual(spatial_compare(a, a)['change_bins_3x3'], (0,)*9)

    def test_direction_tolerance_and_cli(self):
        with tempfile.TemporaryDirectory() as directory:
            a, b = Path(directory)/'a.ppm', Path(directory)/'b.ppm'
            ref = [100] * (3 * 3 * 3)
            candidate = ref.copy()
            candidate[0] = 98   # actual darkening, >1 LSB
            candidate[3] = 101  # +1 LSB brightening: ignored for direction
            self.write_ppm(a, 3, 3, ref)
            self.write_ppm(b, 3, 3, candidate)
            common = [sys.executable, SCRIPT, str(a), str(b),
                      '--spatial-report', '--expect-darkening',
                      '--decoded-reference-range', '0.2,0.85',
                      '--decoded-candidate-range', '0.2,0.85']
            result = subprocess.run(common, text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn('SPATIAL bbox_inclusive=', result.stdout)
            self.assertIn('CHANGE 3x3 rows(top-to-bottom):', result.stdout)
            self.assertEqual(subprocess.run(common + ['--direction-tolerance-8bit', '0'],
                                            capture_output=True).returncode, 1)
            candidate[3] = 110  # strong brightening must fail
            self.write_ppm(b, 3, 3, candidate)
            result = subprocess.run(common, text=True, capture_output=True)
            self.assertEqual(result.returncode, 1)
            self.assertIn('FAILED:', result.stdout)
            candidate[3] = 100
            self.write_ppm(b, 3, 3, candidate)
            self.assertEqual(subprocess.run(common + ['--region', '0.7,0,1,1'],
                                            capture_output=True).returncode, 1)
            self.assertEqual(subprocess.run(common + ['--region', '0,0,0.34,0.34'],
                                            capture_output=True).returncode, 0)
            unequal = common.copy()
            unequal[-1] = '0,0.35'
            self.assertNotEqual(subprocess.run(unequal, capture_output=True).returncode, 0)
            missing = [sys.executable, SCRIPT, str(a), str(b), '--expect-darkening']
            self.assertNotEqual(subprocess.run(missing, capture_output=True).returncode, 0)

    def test_reject_invalid_roi_and_images(self):
        for invalid in ('-0.1,0,1,1', '0,0,1,2', '1,0,0,1', '0,1,1,1',
                        'nan,0,1,1', 'a,b,c,d', '0,0,1'):
            with self.assertRaises(ValueError):
                parse_region(invalid)
        self.assertEqual(parse_region('0.1,0.2,0.8,1'), (0.1,0.2,0.8,1.0))
        with tempfile.TemporaryDirectory() as directory:
            a, b = Path(directory)/'a.ppm', Path(directory)/'b.ppm'
            self.write_ppm(a, 2, 2, [0] * 12)
            self.write_ppm(b, 1, 2, [0] * 6)
            with self.assertRaisesRegex(ValueError, 'dimensions'):
                spatial_compare(a, b)

if __name__ == '__main__':
    unittest.main()
