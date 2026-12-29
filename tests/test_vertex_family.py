import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]

class VertexFamilyTests(unittest.TestCase):
    def test_family_file_round_trip_and_rejection(self):
        compiler = shutil.which('clang++') or shutil.which('g++')
        if not compiler:
            self.skipTest('C++ compiler unavailable')
        with tempfile.TemporaryDirectory() as temp:
            binary = pathlib.Path(temp) / 'vertex-family-test'
            subprocess.run([compiler, '-std=c++20', '-Wall', '-Wextra', '-Werror',
                            '-I', str(ROOT / 'tests/vertex_family_stub'),
                            str(ROOT / 'tests/vertex_family.cpp'), '-o', str(binary)], check=True)
            subprocess.run([str(binary), temp], check=True)

    def test_shader_binaries_are_found_and_decoded_from_a_synthetic_image(self):
        compiler = shutil.which('clang++') or shutil.which('g++')
        if not compiler:
            self.skipTest('C++ compiler unavailable')
        with tempfile.TemporaryDirectory() as temp:
            binary = pathlib.Path(temp) / 'vertex-family-seed-test'
            subprocess.run([compiler, '-std=c++20', '-Wall', '-Wextra', '-Werror',
                            str(ROOT / 'tests/vertex_family_seed.cpp'), '-o', str(binary)], check=True)
            subprocess.run([str(binary), temp], check=True)
