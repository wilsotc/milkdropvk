#!/usr/bin/env python3
"""Regression checks for the data-driven functional-compatibility harness."""
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'scripts'))
import fixture_compatibility as compat


class FixtureCompatibilityTests(unittest.TestCase):
    def test_manifest_pairs_change_only_the_target_property(self):
        import json
        cases = json.loads((ROOT / 'tests/fixtures/milkdrop/cases.json').read_text())['selected']
        paths = {c['path']: ROOT / c['path'] for c in cases}
        self.assertEqual([], compat.validate_pairs(cases, paths))
        self.assertEqual(12, len({c['pair'] for c in cases if 'pair' in c}))

    def test_wrong_setting_fails_instead_of_being_reported_as_supported(self):
        output = compat.check_fields('fixture.feedback',
                                     {'decay': 0.85, 'texWrap': False},
                                     {'decay': 0.99, 'texWrap': True})
        self.assertEqual(2, len(output))
        self.assertIn('decay', output[0])
        self.assertIn('texWrap', output[1])

    def test_float_tolerance_does_not_permit_wrong_types_or_nan(self):
        self.assertTrue(compat.approximately(0.9599999785, 0.96))
        self.assertFalse(compat.approximately(False, 0))
        self.assertFalse(compat.approximately(float('nan'), 0.0))
        self.assertFalse(compat.approximately(1.1, 1.0))

    def test_mesh_range_checks_detect_missing_movement(self):
        self.assertEqual([], compat.check_fields('mesh',
            {'meshMaxOffset': 0.1}, {'meshMaxOffset': {'min': 0.005}}))
        self.assertEqual(1, len(compat.check_fields('mesh',
            {'meshMaxOffset': 0.0}, {'meshMaxOffset': {'min': 0.005}})))
        self.assertEqual(1, len(compat.check_fields('mesh',
            {'meshMaxOffset': 0.1}, {'meshMaxOffset': {'max': 1e-6}})))


if __name__ == '__main__':
    unittest.main()
