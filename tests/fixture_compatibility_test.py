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
        self.assertEqual(26, len({c['pair'] for c in cases if 'pair' in c}))

    def test_composite_shader_filter_order_and_uniform_wiring(self):
        shader = (ROOT / 'shaders/composite.frag').read_text()
        renderer = (ROOT / 'src/renderer/vulkan/vk_renderer.cpp').read_text()
        positions = [shader.index(token) for token in (
            'result * ubo.uvDiagnostic.z',
            'if ((filters & 1) != 0)',
            'if ((filters & 2) != 0)',
            'if ((filters & 4) != 0)',
            'if (ubo.uvDiagnostic.y > 0.5)',
        )]
        self.assertEqual(sorted(positions), positions)
        self.assertIn('classic_composite::flags(presetFeedback_)', renderer)
        self.assertIn('ubo.uvDiagnostic[3]', renderer)
        self.assertIn('ubo.uvDiagnostic.w', shader)
        # Video echo samples the same current image in the presentation pass
        # and must precede gamma and all nonlinear effects.
        self.assertLess(shader.index('vec3 echoed = texture(currentFrame, uv).rgb;'), positions[0])
        self.assertIn('ubo.echoParams[0] = presetFeedback_.videoEchoAlpha', renderer)
        self.assertIn('ubo.echoParams[1] = presetFeedback_.videoEchoZoom', renderer)
        self.assertIn('ubo.echoParams[2]', renderer)

    def test_classic_augmentation_feedback_pass_and_capacity(self):
        renderer = (ROOT / 'src/renderer/vulkan/vk_renderer.cpp').read_text()
        start = renderer.index('bool VkRenderer::recordAndSubmitDraw()')
        feedback = renderer[start:renderer.index('    vkCmdEndRenderPass(cmd);', start)]
        self.assertLess(feedback.index('if (frame.waveVertexCount > 1)'),
                        feedback.index('if (frame.shapeVertexCount >= 3)'))
        self.assertIn('shapePipeline_', feedback)
        self.assertIn('kMaxShapeVertices', renderer)
        self.assertIn('32768', (ROOT / 'src/renderer/vulkan/vk_renderer.h').read_text())
        script = (ROOT / 'src/milkdrop/runtime.cpp').read_text()
        self.assertIn('classic_overlay::generate(', script)
        self.assertIn('renderer.drawShapes(overlays)', script)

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
