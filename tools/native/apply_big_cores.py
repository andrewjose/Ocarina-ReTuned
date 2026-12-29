#!/usr/bin/env python3
"""Android only, off by default: keep the game and render threads on the faster CPU clusters.

The behaviour lives in android/big_cores.h. This script installs that header
and adds two calls: at the top of the render worker and on the first frame of
the game thread, after the renderer and its helper threads exist.
"""
import argparse
from pathlib import Path
import shutil

NATIVE = 'tools/oot3d/native_game_runtime/'
INCLUDE = '#if defined(__ANDROID__)\n#include "retuned_big_cores.h"\n#endif\n'
EDITS = (
    (NATIVE + 'oot3d_native_render_command_stream.cpp',
     'void NativeRenderCommandStream::WorkerLoop() {\n',
     'void NativeRenderCommandStream::WorkerLoop() {\n'
     '#if defined(__ANDROID__)\n'
     '    // Slightly ahead of ordinary threads (Android\'s display priority), not real-time.\n'
     '    RetunedBigCores::PinCurrentThread("render", -4);\n'
     '#endif\n'),
    # Other patches insert directly after RunFrame's opening brace and recognise
    # their own text there, so this one goes after RunFrame's local references.
    (NATIVE + 'oot3d_native_a32_window_frame.cpp',
     '  const auto phaseBeforeFrame = phaseTiming.Values();\n',
     '#if defined(__ANDROID__)\n'
     '  static bool retunedThreadsPlaced = false;\n'
     '  if (!retunedThreadsPlaced) { retunedThreadsPlaced = true; RetunedBigCores::PinCurrentThread("game", 0); }\n'
     '#endif\n'
     '  const auto phaseBeforeFrame = phaseTiming.Values();\n'),
)


def apply(engine):
    engine = Path(engine)
    shutil.copyfile(Path(__file__).parent / 'android/big_cores.h', engine / NATIVE / 'retuned_big_cores.h')
    for relative, before, after in EDITS:
        path = engine / relative
        text = path.read_text()
        if after not in text:
            if text.count(before) != 1:
                raise ValueError('Thread placement context changed: ' + relative)
            text = text.replace(before, after)
        if INCLUDE not in text:
            text = INCLUDE + text
        path.write_text(text)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('engine', type=Path)
    apply(parser.parse_args().engine)
