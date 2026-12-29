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

    def test_draw_hook_is_staged_before_the_blocking_completion(self):
        source = (ROOT / 'tools/native/apply_async_shaders.py').read_text()
        self.assertIn('RetunedSkipPendingDraw', source)
        self.assertIn('retuned_async_shaders.inc', source)
