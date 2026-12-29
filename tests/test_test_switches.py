import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class TestSwitchesTests(unittest.TestCase):
    def test_marker_files_are_created_and_removed(self):
        compiler = shutil.which('clang++') or shutil.which('g++')
        if not compiler:
            self.skipTest('C++ compiler unavailable')
        with tempfile.TemporaryDirectory() as temp:
            binary = pathlib.Path(temp) / 'test-switches-test'
            subprocess.run([compiler, '-std=c++20', '-Wall', '-Wextra', '-Werror',
                            str(ROOT / 'tests/test_switches.cpp'), '-o', str(binary)], check=True)
            subprocess.run([str(binary), temp], check=True)

    def test_markers_match_the_renderer_and_the_panel_draws_the_table(self):
        switches = (ROOT / 'tools/frontend/test_switches.h').read_text()
        for header in ('tools/native/async_shaders.h', 'tools/native/vertex_family.h'):
            marker = [line.split('"')[1] for line in (ROOT / header).read_text().splitlines()
                      if 'kSwitchOffName[]' in line]
            self.assertEqual(len(marker), 1)
            self.assertIn('"' + marker[0] + '", false', switches)
        family = (ROOT / 'tools/native/vertex_family.h').read_text()
        attempts = [line.split('"')[1] for line in family.splitlines() if 'kAttemptsName[]' in line]
        self.assertEqual(len(attempts), 1)
        self.assertIn('"retuned_vertex_family.off", false, "' + attempts[0] + '"}', switches)
        self.assertIn('"/retuned_threads.on"', (ROOT / 'tools/native/android/big_cores.h').read_text())
        self.assertIn('{"Keep the game on the fast CPU cores", "retuned_threads.on", true}', switches)
        clear = (ROOT / 'tools/native/shader_cache_clear.h').read_text()
        once = [line.split('"')[1] for line in clear.splitlines() if 'kMarkerName[]' in line]
        self.assertEqual(len(once), 1)
        self.assertIn('"' + once[0] + '", true}', switches)
        panel = (ROOT / 'tools/frontend/panel_draw.cpp.inc').read_text()
        self.assertIn('ImGui::SeparatorText("Test options")', panel)
        self.assertIn('for(const auto& option:RetunedFrontend::TestSwitches)', panel)
        staging = (ROOT / 'tools/frontend/panel_staging.py').read_text()
        self.assertIn("'test_switches.h'", staging)
