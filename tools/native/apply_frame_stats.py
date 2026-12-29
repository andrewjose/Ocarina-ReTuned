"""Log frame pacing, shader waits and audio underruns for test builds."""
from pathlib import Path


def apply(root):
    base = Path(root) / 'runtime/three_ds_recomp'
    assets = Path(__file__).parent

    def edit(path, before, after):
        source = path.read_text()
        if after in source:
            return
        if source.count(before) != 1:
            raise ValueError('Frame statistics context changed: ' + path.name)
        path.write_text(source.replace(before, after))

    (base / 'include/fast/renderer3ds/retuned_frame_stats.h').write_text((assets / 'frame_stats.h').read_text())
    header = base / 'include/fast/backends/gfx_vulkan.h'
    edit(header, '#include <set>', '#include <set>\n#include "fast/renderer3ds/retuned_frame_stats.h"')
    # After the async runtime and the counters its line reports.
    edit(header, '    Retuned::AsyncShaders::Runtime mRetunedAsync;',
         '    Retuned::AsyncShaders::Runtime mRetunedAsync;\n'
         '    void RetunedFrameStatsTick();\n'
         '    struct RetunedFrameStatistics {\n'
         '        Retuned::FrameWindow Window;\n'
         '        Retuned::ShaderWaits Waits;\n'
         '        // Totals at the last line: the line reports differences.\n'
         '        NativePicaPreparationCounters Counters;\n'
         '        Retuned::AsyncShaders::Counters Async;\n'
         '        uint64_t VulkanPipelines = 0;\n'
         '        uint64_t SkippedAtFrame = 0;\n'
         '    } mRetunedFrameStats;')
    source = base / 'src/fast/backends'
    (source / 'retuned_frame_stats.inc').write_text((assets / 'frame_stats.inc').read_text())
    draw = source / 'gfx_vulkan_pica_draw.cpp'
    edit(draw, 'void GfxRenderingAPIVulkan::TryRenderWorldDebugLines(NativePicaRenderTarget& target) {',
         '#include "retuned_frame_stats.inc"\n\n'
         'void GfxRenderingAPIVulkan::TryRenderWorldDebugLines(NativePicaRenderTarget& target) {')
    # A frame boundary on the render thread, before the per-frame counters are cleared.
    edit(source / 'gfx_vulkan_frame.cpp', '    mScanoutProbe.Consume(mCurrentFrame);',
         '    RetunedFrameStatsTick();\n    mScanoutProbe.Consume(mCurrentFrame);')
    # A draw that completed its program on the render thread.
    edit(draw,
         '                    std::max(mNativePicaPreparationCounters.MaximumCompleteMilliseconds, milliseconds);\n'
         '            }\n'
         '        } else if (selectedProgram == &shaderIt->second) {',
         '                    std::max(mNativePicaPreparationCounters.MaximumCompleteMilliseconds, milliseconds);\n'
         '                mRetunedFrameStats.Waits.Blocked(milliseconds);\n'
         '            }\n'
         '        } else if (selectedProgram == &shaderIt->second) {')
    # The outline coverage pipeline is acquired blocking, after the draw's uploads.
    edit(draw,
         '        const auto* coveragePipeline = drawVariant.FragmentOutputs.SceneDomainTransparentDepthOverlay',
         '        const auto retunedCoverageStart = std::chrono::steady_clock::now();\n'
         '        const auto* coveragePipeline = drawVariant.FragmentOutputs.SceneDomainTransparentDepthOverlay')
    edit(draw,
         '                    : NativePicaPipelineAcquisition::Blocking)\n'
         '            : nullptr;\n',
         '                    : NativePicaPipelineAcquisition::Blocking)\n'
         '            : nullptr;\n'
         '        if (coveragePipeline != nullptr)\n'
         '            mRetunedFrameStats.Waits.Coverage(std::chrono::duration<double, std::milli>(\n'
         '                std::chrono::steady_clock::now() - retunedCoverageStart).count());\n')

    # Host: the audio output's underruns.
    frame = Path(root) / 'tools/oot3d/native_game_runtime/oot3d_native_a32_window_frame.cpp'
    edit(frame, '#include "fast/renderer3ds/pica_surface_debug.h"',
         '#include "fast/renderer3ds/pica_surface_debug.h"\n#include "fast/renderer3ds/retuned_frame_stats.h"')
    edit(frame,
         '    phaseTiming.AudioOutputSeconds += SecondsSince(audioOutputStart);\n'
         '  }\n',
         '    phaseTiming.AudioOutputSeconds += SecondsSince(audioOutputStart);\n'
         '  }\n'
         '  if (!launch.DisableAudio && audioPlayer != nullptr && audioPlayer->IsInitialized()) {\n'
         '    // ReTuned: crackle shows as underruns of the output buffer.\n'
         '    static Retuned::AudioUnderrunLog retunedUnderruns;\n'
         '    const uint64_t underruns = audioPlayer->OutputUnderruns();\n'
         '    uint64_t fresh = 0;\n'
         '    if (retunedUnderruns.Take(std::chrono::steady_clock::now(), underruns, fresh))\n'
         '      std::fprintf(stderr, "RETUNED_AUDIO underruns=%llu new=%llu buffered_frames=%d\\n",\n'
         '                   static_cast<unsigned long long>(underruns), static_cast<unsigned long long>(fresh),\n'
         '                   static_cast<int>(audioPlayer->Buffered()));\n'
         '  }\n')
