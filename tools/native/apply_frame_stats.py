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
         '    void RetunedLogBuild(const std::filesystem::path& cacheDirectory);\n'
         '    struct RetunedFrameStatistics {\n'
         '        Retuned::FrameWindow Window;\n'
         '        Retuned::ShaderWaits Waits;\n'
         '        // Totals at the last line: the line reports differences.\n'
         '        NativePicaPreparationCounters Counters;\n'
         '        Retuned::AsyncShaders::Counters Async;\n'
         '        Retuned::AsyncShaders::RawJobCounters RawAsync;\n'
         '        uint64_t RawFragments = 0, RawFragmentMicroseconds = 0, GraceSameFrame = 0;\n'
         '        double GraceMilliseconds = 0.0;\n'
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
    edit(source / 'gfx_vulkan_lifecycle.cpp', '    ConfigureRetunedAsyncShaders(VulkanShaderCacheDirectory());',
         '    ConfigureRetunedAsyncShaders(VulkanShaderCacheDirectory());\n'
         '    RetunedLogBuild(VulkanShaderCacheDirectory());')
    # Linking an always-available program: the longest one of the interval.
    edit(draw,
         '                        std::max(mNativePicaPreparationCounters.MaximumUberAcquireMilliseconds, acquired);\n',
         '                        std::max(mNativePicaPreparationCounters.MaximumUberAcquireMilliseconds, acquired);\n'
         '                    mRetunedFrameStats.Waits.UberLink(acquired);\n')
    # The specialized pipeline is asked for in the background; when the render
    # thread had to make it itself (or its program, or wait for a job that was
    # making it), that happened up to the end of this call. A pipeline adopted
    # from a background job is not a wait.
    edit(draw,
         '            bool specializedPending = false;\n'
         '            selectedPipeline = &GetOrCreateNativePicaPipeline(\n'
         '                effectiveDraw, shaderIt->second, shaderVariant.Reactive,\n'
         '                shaderVariant.Domain, shaderVariant.RequestedFeatures,\n'
         '                shaderVariant.AppliedFeatures, true, false, false,\n'
         '                backgroundAcquisition, &specializedPending, retunedRawBackground);\n',
         '            bool specializedPending = false;\n'
         '            const auto retunedRawStart = std::chrono::steady_clock::now();\n'
         '            selectedPipeline = &GetOrCreateNativePicaPipeline(\n'
         '                effectiveDraw, shaderIt->second, shaderVariant.Reactive,\n'
         '                shaderVariant.Domain, shaderVariant.RequestedFeatures,\n'
         '                shaderVariant.AppliedFeatures, true, false, false,\n'
         '                backgroundAcquisition, &specializedPending, retunedRawBackground);\n'
         '            if (mRetunedAsync.RawBlocks != retunedRawBlocksBefore)\n'
         '                mRetunedFrameStats.Waits.RawVulkan(\n'
         '                    retunedRawInlineMilliseconds + std::chrono::duration<double, std::milli>(\n'
         '                        std::chrono::steady_clock::now() - retunedRawStart).count());\n')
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

    # Host: what the audio output did.
    frame = Path(root) / 'tools/oot3d/native_game_runtime/oot3d_native_a32_window_frame.cpp'
    edit(frame, '#include "fast/renderer3ds/pica_surface_debug.h"',
         '#include "fast/renderer3ds/pica_surface_debug.h"\n#include "fast/renderer3ds/retuned_frame_stats.h"')
    edit(frame,
         '    phaseTiming.AudioOutputSeconds += SecondsSince(audioOutputStart);\n'
         '  }\n',
         '    phaseTiming.AudioOutputSeconds += SecondsSince(audioOutputStart);\n'
         '  }\n'
         '  if (!launch.DisableAudio && audioPlayer != nullptr && audioPlayer->IsInitialized()) {\n'
         '    // ReTuned: crackle in numbers. Underruns and overflows are the ring\'s, late\n'
         '    // callbacks the device\'s; the rates show a drift between the two clocks.\n'
         '    static Retuned::AudioStatsLog retunedAudio;\n'
         '    Retuned::AudioTotals totals = Retuned::AudioOutputStats.Read();\n'
         '    totals.Underruns = audioPlayer->OutputUnderruns();\n'
         '    Retuned::AudioLine line;\n'
         '    if (retunedAudio.Take(std::chrono::steady_clock::now(), totals, line))\n'
         '      std::fprintf(stderr,\n'
         '                   "RETUNED_AUDIO underruns=%llu new=%llu buffered_frames=%d overflows=%llu new_overflows=%llu "\n'
         '                   "dropped_frames=%llu late_callbacks=%llu new_late=%llu max_gap_ms=%.1f clipped_samples=%llu "\n'
         '                   "new_clipped=%llu seconds=%.1f produced_hz=%.1f consumed_hz=%.1f\\n",\n'
         '                   static_cast<unsigned long long>(line.Totals.Underruns),\n'
         '                   static_cast<unsigned long long>(line.Fresh.Underruns), static_cast<int>(audioPlayer->Buffered()),\n'
         '                   static_cast<unsigned long long>(line.Totals.Overflows),\n'
         '                   static_cast<unsigned long long>(line.Fresh.Overflows),\n'
         '                   static_cast<unsigned long long>(line.Fresh.DroppedFrames),\n'
         '                   static_cast<unsigned long long>(line.Totals.LateCallbacks),\n'
         '                   static_cast<unsigned long long>(line.Fresh.LateCallbacks),\n'
         '                   Retuned::AudioOutputStats.TakeMaximumGapMicroseconds() / 1000.0,\n'
         '                   static_cast<unsigned long long>(line.Totals.ClippedSamples),\n'
         '                   static_cast<unsigned long long>(line.Fresh.ClippedSamples), line.Seconds, line.ProducedHz,\n'
         '                   line.ConsumedHz);\n'
         '  }\n')
