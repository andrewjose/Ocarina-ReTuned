import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class AsyncShadersTests(unittest.TestCase):
    def test_eligibility_switch_and_deadline_policy(self):
        compiler = shutil.which('clang++') or shutil.which('g++')
        if not compiler:
            self.skipTest('C++ compiler unavailable')
        with tempfile.TemporaryDirectory() as temp:
            binary = pathlib.Path(temp) / 'async-shaders-test'
            subprocess.run([compiler, '-std=c++20', '-Wall', '-Wextra', '-Werror',
                            str(ROOT / 'tests/async_shaders.cpp'), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

    def test_background_jobs_with_real_threads(self):
        compiler = shutil.which('clang++') or shutil.which('g++')
        if not compiler:
            self.skipTest('C++ compiler unavailable')
        with tempfile.TemporaryDirectory() as temp:
            binary = pathlib.Path(temp) / 'async-raw-jobs-test'
            subprocess.run([compiler, '-std=c++20', '-Wall', '-Wextra', '-Werror', '-pthread',
                            str(ROOT / 'tests/async_raw_jobs.cpp'), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True, timeout=120)

    def test_draw_hook_is_staged_before_the_blocking_completion(self):
        source = (ROOT / 'tools/native/apply_async_shaders.py').read_text()
        self.assertIn('RetunedSkipPendingDraw', source)
        self.assertIn('retuned_async_shaders.inc', source)

    def test_plain_vulkan_path_is_staged(self):
        source = (ROOT / 'tools/native/apply_async_shaders.py').read_text()
        renderer = (ROOT / 'tools/native/async_shaders.inc').read_text()
        self.assertIn('retuned_async_raw_jobs.h', source)
        # Decided before the program is looked up, and handed to both pipeline requests.
        self.assertIn('RetunedRawDrawReason(draw, nativeMemoryOnly)', source)
        self.assertEqual(source.count('&specializedPending, retunedRawBackground);'), 2)
        self.assertEqual(source.count('&retunedCoveragePending, retunedRawBackground);'), 1)
        # A draw that may not be left out prepares on the render thread.
        self.assertIn('if (mRetunedAsync.Enabled && mRetunedAsync.RawVulkan && !retunedRawBackground) {', source)
        # One creation function for both threads; the replaced text is checked by content.
        self.assertIn('RAW_CREATION_SHA256', source)
        self.assertEqual(renderer.count('vkCreateGraphicsPipelines('), 1)
        self.assertIn('CheckNativeVk(RetunedCreateRawPipeline(mDevice, retunedDescription, pipeline)', source)
        self.assertIn('RetunedCreateRawPipeline(device, *description, result.Pipeline)', renderer)
        # The ReFramed renderer port, applied later, anchors on this call standing alone.
        self.assertNotIn('    EnsureNativePicaVulkanShaderModules(draw, shader);', source)
        reframed = (ROOT / 'tools/reframed/apply_renderer_port.py').read_text()
        self.assertIn("edit(pipelines,'    EnsureNativePicaVulkanShaderModules(draw, shader);'", reframed)
        # Nothing a job reads or makes is destroyed under it.
        self.assertIn("'    RetunedResetRawAsync(false);\\n'", source)
        self.assertIn("'    RetunedResetRawAsync(true);\\n'", source)
        # The mode no longer turns itself off without owned draws, and says which path it is on.
        self.assertNotIn('no_owned_draws', renderer)
        self.assertIn('deadline_ms=%lld path=%s', renderer)
        self.assertIn('RETUNED_RENDER_PATH path=%s api=%u.%u.%u driver_id=%u',
                      (ROOT / 'tools/native/async_shaders.h').read_text())

    def test_canonical_replay_flag_is_staged_for_native_frame_only(self):
        patch = (ROOT / 'tools/native/apply_async_shaders.py').read_text()
        renderer = (ROOT / 'tools/native/async_shaders.inc').read_text()
        header = (ROOT / 'tools/native/async_shaders.h').read_text()
        self.assertEqual(patch.count('RetunedCanonicalReplay'), 3)
        self.assertIn("kind == Oot3dPicaPresentationExecutionKind::NativeFrame,", patch)
        # Never the dependency flush, and the flag follows the schedule it describes.
        self.assertNotIn("kind == Oot3dPicaPresentationExecutionKind::DependencyFlush,", patch)
        self.assertIn('mRetunedAsync.CanonicalReplay = sequence.RetunedCanonicalReplay;', patch)
        self.assertLess(patch.index('mNativePicaCompositionSchedule = std::move(compiled);'),
                        patch.index('mRetunedAsync.CanonicalReplay = sequence.RetunedCanonicalReplay;'))
        self.assertIn('bool CanonicalReplay = false;', header)
        self.assertIn('WaitsForGuestMemory(nativeMemoryOnly, mRetunedAsync.CanonicalReplay)', renderer)
        # The renderer's own nativeMemoryOnly (it picks the canonical variant) is not touched.
        self.assertNotIn('nativeMemoryOnly = ', patch)

