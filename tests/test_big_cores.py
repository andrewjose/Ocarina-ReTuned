import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/native'))


class BigCoresTests(unittest.TestCase):
    def test_cluster_selection_and_keeper_pass(self):
        compiler = shutil.which('clang++') or shutil.which('g++')
        if not compiler:
            self.skipTest('C++ compiler unavailable')
        with tempfile.TemporaryDirectory() as temp:
            binary = pathlib.Path(temp) / 'big-cores-test'
            subprocess.run([compiler, '-std=c++20', '-Wall', '-Wextra', '-Werror', '-pthread',
                            str(ROOT / 'tests/big_cores.cpp'), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

    def test_edits_apply_once_and_are_android_only(self):
        from apply_big_cores import EDITS, INCLUDE, apply
        with tempfile.TemporaryDirectory() as temp:
            engine = pathlib.Path(temp)
            originals = {}
            for relative, before, _ in EDITS:
                path = engine / relative
                path.parent.mkdir(parents=True, exist_ok=True)
                originals[relative] = '#include <utility>\n\n' + before + '    work();\n}\n'
                path.write_text(originals[relative])
            apply(engine)
            first = {relative: (engine / relative).read_text() for relative, _, _ in EDITS}
            apply(engine)
            for relative, before, after in EDITS:
                text = (engine / relative).read_text()
                self.assertEqual(text, first[relative])
                self.assertEqual(text.count('RetunedBigCores::PinCurrentThread('), 1)
                self.assertTrue(text.startswith(INCLUDE))
                # Without __ANDROID__ the translation unit is the original one.
                kept, skipping = [], 0
                for line in text.splitlines(keepends=True):
                    if line.startswith('#if defined(__ANDROID__)'):
                        skipping += 1
                    elif line.startswith('#endif') and skipping:
                        skipping -= 1
                    elif not skipping:
                        kept.append(line)
                self.assertEqual(''.join(kept), originals[relative])
            self.assertTrue((engine / 'tools/oot3d/native_game_runtime/retuned_big_cores.h').is_file())
            (engine / EDITS[0][0]).write_text('changed upstream\n')
            with self.assertRaises(ValueError):
                apply(engine)


if __name__ == '__main__':
    unittest.main()
