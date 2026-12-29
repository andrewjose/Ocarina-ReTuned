import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class ShaderCacheClearTests(unittest.TestCase):
    def test_only_generated_files_are_removed_once(self):
        compiler = shutil.which('clang++') or shutil.which('g++')
        if not compiler:
            self.skipTest('C++ compiler unavailable')
        with tempfile.TemporaryDirectory() as temp:
            binary = pathlib.Path(temp) / 'shader-cache-clear-test'
            subprocess.run([compiler, '-std=c++20', '-Wall', '-Wextra', '-Werror',
                            str(ROOT / 'tests/shader_cache_clear.cpp'), '-o', str(binary)], check=True)
            subprocess.run([str(binary), temp], check=True)

    def test_the_renderer_clears_before_it_reads_a_cache(self):
        patch = (ROOT / 'tools/native/apply_shader_cache_clear.py').read_text()
        self.assertLess(patch.index('ClearIfRequested('), patch.index("'    ConfigureNativePicaAotShaders();')"))
        self.assertIn('RETUNED_CLEAR_CACHES files=%zu failed=%zu', patch)
        self.assertNotIn('remove_all', (ROOT / 'tools/native/shader_cache_clear.h').read_text())
        port = (ROOT / 'tools/native/apply_common_port.py').read_text()
        self.assertIn('apply_shader_cache_clear(root)', port)

    def test_the_first_picture_waits_for_skipped_draws(self):
        patch = (ROOT / 'tools/native/apply_async_shaders.py').read_text()
        self.assertIn('bool drawsSkipped = false) noexcept {', patch)
        self.assertIn('milliseconds < kSteadyFrameMilliseconds && !drawsSkipped', patch)
        self.assertIn('SkippedTotal.fetch_add', (ROOT / 'tools/native/async_shaders.inc').read_text())
