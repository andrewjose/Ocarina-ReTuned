"""The on-device compiler flags: shipped default, and the opt-in -O2 build."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

MODULE = Path(__file__).resolve().parents[1] / 'tools/native/android/rom_preparation.py'
spec = importlib.util.spec_from_file_location('android_title_flags', MODULE)
android = importlib.util.module_from_spec(spec)
spec.loader.exec_module(android)


class AndroidTitleFlags(unittest.TestCase):
    def test_default_flags_keep_the_shipped_object_identity(self):
        # Changing this list makes every phone recompile all units on update.
        self.assertEqual(android.title_flags(), ['-O1', '-g0', '-fPIC', '-fvisibility=hidden',
            '-fvisibility-inlines-hidden', '-ffp-contract=off', '-fexceptions'])

    def test_o2_only_replaces_the_optimization_level(self):
        flags = android.title_flags(True)
        self.assertEqual(flags[:2], ['-O2', '-mtune=cortex-a76'])
        self.assertEqual(flags[2:], android.title_flags()[1:])
        self.assertIn('-ffp-contract=off', flags)
        self.assertFalse([flag for flag in flags if flag.startswith(('-march', '-mcpu', '-ffast-math'))])

    def test_o2_is_selected_by_marker_file_or_environment_only(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.assertFalse(android.title_o2_requested(root, {}))
            self.assertFalse(android.title_o2_requested(None, {}))
            self.assertFalse(android.title_o2_requested(root, {'RETUNED_TITLE_O2': '0'}))
            self.assertTrue(android.title_o2_requested(None, {'RETUNED_TITLE_O2': '1'}))
            (root / android.TITLE_O2_MARKER).write_bytes(b'')
            self.assertTrue(android.title_o2_requested(root, {}))

    def test_o2_budgets_more_memory_per_compiler(self):
        gib = 1024 ** 3
        self.assertEqual(android.compilation_workers(8, 8*gib, 5*gib), 3)
        self.assertEqual(android.compilation_workers(8, 8*gib, 5*gib, 4, android.TITLE_O2_MEMORY), 2)
        self.assertEqual(android.compilation_workers(8, 4*gib, 2*gib, 4, android.TITLE_O2_MEMORY), 1)


if __name__ == '__main__':
    unittest.main()
