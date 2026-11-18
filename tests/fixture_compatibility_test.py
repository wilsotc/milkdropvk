#!/usr/bin/env python3
"""Regression checks for the data-driven functional-compatibility harness."""
import sys
import contextlib
import io
from unittest.mock import patch
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'scripts'))
import fixture_compatibility as compat
import check_augmentation_order as augmentation
import check_center_darkening as center_darkening
import check_motion_field as motion_field
import check_blur_schedule as blur_schedule
import check_warp_grid as warp_grid
import check_reference_warp as reference_warp
import check_vertex_polar as vertex_polar


class FixtureCompatibilityTests(unittest.TestCase):
    def test_vertex_polar_interpolation(self):
        w,h=160,90
        for warp, fn in ((True,vertex_polar.warp_grid),(False,vertex_polar.comp_grid)):
            def capture(f):
                return w,h,bytes(c for y in range(h) for x in range(w)
                    for c in vertex_polar.rgb(f((x+.5)/w,(y+.5)/h,w,h)))
            maximum,mean,old=vertex_polar.check(capture(fn),warp)
            self.assertEqual((maximum,mean),(0,0))
            self.assertGreaterEqual(old,3)
            maximum,mean,old=vertex_polar.check(capture(lambda u,v,w,h: vertex_polar.analytic(u,v,w,h,warp)),warp)
            self.assertGreater(maximum,2)
            self.assertEqual(old,0)
        renderer=(ROOT/'src/renderer/vulkan/vk_renderer.cpp').read_text()
        self.assertIn('/preset_composite.vert.spv',renderer)
        self.assertIn('30u * 22u * 6u',renderer)
        self.assertIn('vPolar=mdShaderWarpVertexPolar', (ROOT/'src/milkdrop/preset_gpu_warp.cpp').read_text())
        self.assertIn('vPolar = mdShaderWarpVertexPolar', (ROOT/'shaders/mesh_warp.vert').read_text())

    def test_full_warp_grid_interpolation(self):
        # Keep the vertex and fragment interfaces aligned with the generated shader.
        vert = (ROOT / 'shaders/mesh_warp.vert').read_text()
        frag = (ROOT / 'shaders/mesh_feedback.frag').read_text()
        gpu = (ROOT / 'src/milkdrop/preset_gpu_warp.cpp').read_text()
        runtime = (ROOT / 'src/milkdrop/runtime.cpp').read_text()
        self.assertIn('vGlobalUV = globalWarpUV(vUV);', vert)
        self.assertIn('vGlobalUV + vUVOffset', frag)
        self.assertNotIn('globalWarpUV(vUV)', frag)
        self.assertIn('vGlobalUV=globalWarpUV(uv);', gpu)
        self.assertIn('vGlobalUV=globalWarpUV(vUV);', gpu)
        self.assertIn('!useLocal || preset_.hasGpuWarp()', runtime)
        # The new coarse-grid test must reject the previous analytic mapping.
        w, h = 80, 45
        for local in (False, True):
            for frame in (1, 61):
                def capture(fn):
                    return w,h,bytes(c for y in range(h) for x in range(w)
                                     for c in fn((x+.5)/w,(y+.5)/h,w,h,(frame-1)/60,local))
                maxerr,mean,analytic = warp_grid.check(capture(warp_grid.grid_uv),frame,local)
                self.assertEqual((0,0), (maxerr,mean))
                self.assertGreaterEqual(analytic, 5)
                maxerr,mean,analytic = warp_grid.check(capture(reference_warp.reference),frame,local)
                self.assertGreater(maxerr, 3)
                self.assertEqual(0, analytic)

    def test_persistent_blur_schedule(self):
        renderer = (ROOT / 'src/renderer/vulkan/vk_renderer.cpp').read_text()
        draw = renderer[renderer.index('bool VkRenderer::recordAndSubmitDraw()'):]
        tokens = ('initializeBlurPyramid(cmd);', 'recordBlurProbe(cmd, 0)',
                  'vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, warpPipeline)',
                  'if (warpUsesBlur || compositeUsesBlur)',
                  'recordBlurPyramid(cmd, feedbackTargets_[readIndex].image)',
                  'recordBlurProbe(cmd, 1)', 'vkCmdBeginRenderPass(cmd, &compositeBegin')
        positions = [draw.index(token) for token in tokens]
        self.assertEqual(sorted(positions), positions)
        self.assertEqual(1, draw.count('recordBlurPyramid(cmd,'))
        header = (ROOT / 'src/renderer/vulkan/vk_renderer.h').read_text()
        self.assertIn('std::array<BlurTarget, 3> blurTargets_', header)

    def test_blur_schedule_capture_checker(self):
        for name, color in blur_schedule.EXPECTED.items():
            with self.subTest(name=name):
                self.assertTrue(blur_schedule.matches((80, 80, bytes(color)*6400), color))
                wrong = ((color[0]+128)%256, color[1], color[2])
                self.assertFalse(blur_schedule.matches((80, 80, bytes(wrong)*6400), color))
        self.assertFalse(blur_schedule.matches((80,80,bytes((191,191,191))*6400),
                                               blur_schedule.EXPECTED['both_2']))

    def test_quiet_mode_reports_failures(self):
        report = {'summary': {'total': 1, 'cpu_passed': 0, 'failed': 1},
                  'failures': ['fixture: expected True, got False']}
        output = io.StringIO()
        with patch.object(compat, 'analyze', return_value=report), contextlib.redirect_stdout(output):
            self.assertEqual(1, compat.main(['--probe', 'unused', '--quiet']))
        self.assertIn('FAIL fixture: expected True, got False', output.getvalue())
        report['summary'].update(cpu_passed=1, failed=0)
        report['failures'] = []
        output = io.StringIO()
        with patch.object(compat, 'analyze', return_value=report), contextlib.redirect_stdout(output):
            self.assertEqual(0, compat.main(['--probe', 'unused', '--quiet']))
        self.assertEqual('', output.getvalue())

    def test_manifest_pairs_change_only_the_target_property(self):
        import json
        cases = json.loads((ROOT / 'tests/fixtures/milkdrop/cases.json').read_text())['selected']
        paths = {c['path']: ROOT / c['path'] for c in cases}
        self.assertEqual([], compat.validate_pairs(cases, paths))
        self.assertEqual(75, len({c['pair'] for c in cases if 'pair' in c}))

    def test_custom_wave_audio_fixtures_are_deterministic_and_isolated(self):
        import json
        cases = json.loads((ROOT / 'tests/fixtures/milkdrop/cases.json').read_text())['selected']
        audio_cases = [c for c in cases if c.get('group') == 'custom_wave_audio']
        self.assertEqual(9, len(audio_cases))
        self.assertTrue(all(c['semantic_expectations'].get('probe_signal') ==
                            'stereo_calibration_v1' for c in audio_cases))
        self.assertIn('command.append(signal)',
                      (ROOT / 'scripts/fixture_compatibility.py').read_text())
        sampler = (ROOT / 'src/milkdrop/custom_wave_geometry.h').read_text()
        self.assertIn('kClassicPcmSamples = 480', sampler)
        self.assertIn('previousSampleWeight(params.smoothing)', sampler)
        self.assertIn('kNormalizedPcmScale = 0.004f * 128.0f', sampler)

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
        self.assertIn('ubo.echoParams[3] = presetFeedback_.classicHueAmount', renderer)
        self.assertIn('ubo.echoParams.w > 0.001', shader)
        self.assertIn('result * ubo.uvDiagnostic.z * tint', shader)
        self.assertIn('#include "warp_uv_common.glsl"', shader)
        # Authored composite consumes raw hue and never the classic amount.
        translator = (ROOT / 'src/milkdrop/pixel_shader_translator.h').read_text()
        self.assertNotIn('ubo.echoParams.w', translator)

    def test_classic_augmentation_feedback_pass_and_capacity(self):
        renderer = (ROOT / 'src/renderer/vulkan/vk_renderer.cpp').read_text()
        start = renderer.index('bool VkRenderer::recordAndSubmitDraw()')
        feedback = renderer[start:renderer.index('    // The feedback render pass ends', start)]
        tokens = ('drawShapeLayer(ShapeLayer::Motion, frame.compositeDescriptorSet)',
                  'vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, warpPipeline)',
                  'drawShapeLayer(ShapeLayer::Custom, frame.shapeDescriptorSet)',
                  'for (const auto& range : customWaveRanges_)',
                  'vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, selected)',
                  'const auto plan = planWaveDraws(',
                  'drawShapeLayer(ShapeLayer::Native, frame.shapeDescriptorSet)',
                  'drawShapeLayer(ShapeLayer::CenterDarkening, frame.shapeDescriptorSet)',
                  'drawShapeLayer(ShapeLayer::Borders, frame.shapeDescriptorSet)')
        positions = [feedback.index(token) for token in tokens]
        self.assertEqual(sorted(positions), positions)
        self.assertIn('motionBegin.framebuffer = feedbackTargets_[readIndex].framebuffer', feedback)
        self.assertIn('if (feedbackHasFrame_ && motionFirst != motionEnd)', feedback)
        self.assertIn('attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD', renderer)
        self.assertIn('VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT', renderer)
        self.assertIn('shapePipeline_', feedback)
        self.assertIn('kMaxShapeVertices', renderer)
        self.assertIn('32768', (ROOT / 'src/renderer/vulkan/vk_renderer.h').read_text())
        script = (ROOT / 'src/milkdrop/runtime.cpp').read_text()
        for token in ('renderer.drawShapes(motion, ShapeLayer::Motion)',
                      'renderer.drawShapes(customShapes, ShapeLayer::Custom)',
                      'renderer.drawCustomWaves(customWaves)',
                      'renderer.drawShapes(center, ShapeLayer::CenterDarkening)',
                      'renderer.drawShapes(borders, ShapeLayer::Borders)'):
            self.assertIn(token, script)
        self.assertLess(script.index('preset_.customShapeGeometry('),
                        script.index('preset_.customWaveGeometry('))

    def test_motion_field_capture_checker(self):
        w, h = 1600, 900
        def capture(intervals):
            data = bytearray(w*h*3)
            for lo, hi in intervals:
                for x in range(int(w*lo),int(w*hi)):
                    data[(h//2*w+x)*3+1]=255
            return w,h,bytes(data)
        control=capture(((1/7,1/7+0.002),(5/7,5/7+0.002)))
        correct=capture(((0.0286,1/7),(5/7,0.783)))
        reversed_field=capture(((1/7,0.257),(0.646,5/7)))
        self.assertTrue(all(motion_field.check(control,correct,correct).values()))
        self.assertFalse(motion_field.check(control,correct,reversed_field)['CPU mesh: both local displacements'])
        self.assertFalse(motion_field.check(correct,correct,correct)['control has no long trails'])

    def test_augmentation_capture_checker(self):
        w, h = 160, 100
        def capture(native_last):
            data = bytearray()
            for y in range(h):
                for x in range(w):
                    rgb = (255, 0, 0)
                    if x in (79, 80) and not native_last: rgb = (0, 0, 255)
                    if y in (49, 50): rgb = (0, 255, 0)
                    if x in (79, 80) and native_last: rgb = (0, 0, 255)
                    if x < 12 or y < 8 or x >= 148 or y >= 92: rgb = (255, 255, 0)
                    data.extend(rgb)
            return w, h, bytes(data)
        self.assertTrue(all(augmentation.check_order(capture(True)).values()))
        self.assertFalse(augmentation.check_order(capture(False))['blue native wave above custom wave'])
        black = (w, h, bytes(w*h*3))
        green = (w, h, bytes([0, 200, 0]) * (w*h))
        self.assertTrue(all(augmentation.check_motion(black, green).values()))
        self.assertFalse(augmentation.check_motion(green, green)['decay zero removes motion vectors'])

    def test_center_darkening_capture_checker(self):
        w, h = 1600, 900
        def capture(darken):
            data = bytearray([166,166,166]) * (w*h)
            if darken:
                for y in range(h//2-23,h//2+24):
                    for x in range(w//2-23,w//2+24):
                        weight = max(0, 1-(abs(x+0.5-w/2)+abs(y+0.5-h/2))/22.5)
                        v = round(166*(1-weight*23/255))
                        pos = (y*w+x)*3
                        data[pos:pos+3] = bytes([v]*3)
            return w,h,bytes(data)
        off, on = capture(False), capture(True)
        self.assertTrue(all(center_darkening.check(off,on,on,on).values()))
        self.assertFalse(center_darkening.check(off,off,on,on)['enabled center darkens locally'])
        self.assertFalse(center_darkening.check(off,on,off,on)['authored composite sees dimmed feedback'])
        self.assertFalse(center_darkening.check(off,on,on,off)['dimming persists after EEL disables it'])

    def test_textured_and_additive_shape_feedback_wiring(self):
        renderer = (ROOT / 'src/renderer/vulkan/vk_renderer.cpp').read_text()
        header = (ROOT / 'src/renderer/vulkan/vk_renderer.h').read_text()
        vert = (ROOT / 'shaders/shape.vert').read_text()
        frag = (ROOT / 'shaders/shape.frag').read_text()
        self.assertIn('shapeAdditivePipeline_', renderer)
        self.assertIn('frame.shapeDescriptorSet', renderer)
        self.assertIn('feedbackTargets_[readIndex].view', renderer)
        self.assertIn('feedbackRepeatSampler_', renderer)
        self.assertIn('out[i].textured = v.textured', renderer)
        self.assertIn('batch[first - base].additive', renderer)
        self.assertIn('kShapeVertexHardLimit', header)
        self.assertIn('inTextured', vert)
        self.assertIn('texture(previousFeedback, vUV)', frag)

    def test_custom_wave_draw_ranges_do_not_join_slots(self):
        renderer = (ROOT / 'src/renderer/vulkan/vk_renderer.cpp').read_text()
        header = (ROOT / 'src/renderer/vulkan/vk_renderer.h').read_text()
        runtime = (ROOT / 'src/milkdrop/runtime.cpp').read_text()
        self.assertIn('kMaxWaveVertexCount = 6144', header)
        self.assertIn('customWaveRanges_.push_back(', renderer)
        self.assertIn('for (const auto& range : customWaveRanges_)', renderer)
        self.assertIn('drawWaveRange(range.count, range.first, range.thick)', renderer)
        self.assertIn('wave_raster::passCount(true)', renderer)
        self.assertIn('translated.x += shift.x', renderer)
        self.assertIn('translated.y += shift.y', renderer)
        self.assertIn('wavePointAlphaPipeline_', renderer)
        self.assertIn('wavePointPipeline_', renderer)
        self.assertIn('waveAlphaPipeline_', renderer)
        self.assertIn('renderer.drawCustomWaves(customWaves)', runtime)
        self.assertIn('presetFeedback_.waveThick', renderer)
        self.assertIn('wave.thick', renderer)
        # Custom lines draw after polygons but before native lines.
        feedback = renderer[renderer.index('bool VkRenderer::recordAndSubmitDraw()'):]
        self.assertLess(feedback.index('drawShapeLayer(ShapeLayer::Custom,'),
                        feedback.index('for (const auto& range : customWaveRanges_)'))
        self.assertLess(feedback.index('for (const auto& range : customWaveRanges_)'),
                        feedback.index('const auto plan = planWaveDraws('))

    def test_custom_wave_legacy_color_wrapping_is_not_clamping(self):
        source = (ROOT / 'src/milkdrop/custom_wave_geometry.h').read_text()
        self.assertIn('wrapColor8(f("r", params.r))', source)
        self.assertIn('wrapColor8(f("g", params.g))', source)
        self.assertIn('wrapColor8(f("b", params.b))', source)
        self.assertIn('wrapColor8(f("a", params.a))', source)
        self.assertNotIn('std::clamp(f("r", params.r)', source)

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
