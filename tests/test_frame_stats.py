import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class FrameStatsTests(unittest.TestCase):
    def test_frame_window_shader_waits_and_audio_underruns(self):
        compiler = shutil.which('clang++') or shutil.which('g++')
        if not compiler:
            self.skipTest('C++ compiler unavailable')
        with tempfile.TemporaryDirectory() as temp:
            binary = pathlib.Path(temp) / 'frame-stats-test'
            subprocess.run([compiler, '-std=c++20', '-Wall', '-Wextra', '-Werror',
                            str(ROOT / 'tests/frame_stats.cpp'), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

    def test_pipeline_cache_checkpoint_schedule(self):
        compiler = shutil.which('clang++') or shutil.which('g++')
        if not compiler:
            self.skipTest('C++ compiler unavailable')
        with tempfile.TemporaryDirectory() as temp:
            binary = pathlib.Path(temp) / 'pipeline-cache-schedule-test'
            subprocess.run([compiler, '-std=c++20', '-Wall', '-Wextra', '-Werror',
                            str(ROOT / 'tests/pipeline_cache_schedule.cpp'), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

    def test_the_log_line_names_every_field(self):
        line = (ROOT / 'tools/native/frame_stats.inc').read_text()
        for field in ('seconds', 'frames', 'avg_ms', 'worst_ms', 'over50', 'over100', 'over250', 'blocked_draws',
                      'blocked_ms', 'max_blocked_ms', 'skipped_draws', 'deadline_blocks', 'ineligible_blocks',
                      'pending_max_ms', 'uber_draws', 'specialized_draws', 'coverage_blocks',
                      'raw_vulkan_pipelines', 'uber_unavailable'):
            self.assertIn(field + '=', line)

    def test_the_audio_line_names_every_field(self):
        patch = (ROOT / 'tools/native/apply_frame_stats.py').read_text()
        for field in ('underruns', 'new', 'buffered_frames', 'overflows', 'new_overflows', 'dropped_frames',
                      'late_callbacks', 'new_late', 'max_gap_ms', 'clipped_samples', 'new_clipped', 'seconds',
                      'produced_hz', 'consumed_hz'):
            self.assertIn(field + '=', patch)
        player = (ROOT / 'tools/native/audio/SDLAudioPlayer.cpp').read_text()
        self.assertIn('RETUNED_AUDIO_DEVICE driver=', player)
        # The port without the frame statistics still builds.
        self.assertIn('__has_include("fast/renderer3ds/retuned_frame_stats.h")', player)

