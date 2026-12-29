"""Leave a draw out of the frame while its pipeline is prepared in the background."""
from pathlib import Path


def apply(root):
    base = Path(root) / 'runtime/three_ds_recomp'
    assets = Path(__file__).parent

    def edit(name, before, after):
        path = base / name
        source = path.read_text()
        if after in source:
            return
        if source.count(before) != 1:
            raise ValueError('Async shader context changed: ' + name)
        path.write_text(source.replace(before, after))

    (base / 'include/fast/renderer3ds/retuned_async_shaders.h').write_text((assets / 'async_shaders.h').read_text())
    header = 'include/fast/backends/gfx_vulkan.h'
    # Not next to another ReTuned include: each patch finds its own insertion intact when applied again.
    edit(header, '#include <optional>', '#include <optional>\n#include "fast/renderer3ds/retuned_async_shaders.h"')
    edit(header,
         '    NativePicaPreparationMode mNativePicaPreparationMode = NativePicaPreparationMode::Synchronous;',
         '    NativePicaPreparationMode mNativePicaPreparationMode = NativePicaPreparationMode::Synchronous;\n'
         '    void ConfigureRetunedAsyncShaders(const std::filesystem::path& cacheDirectory);\n'
         '    bool RetunedSkipPendingDraw(const GfxNativePicaDrawView& draw, const NativePicaShaderProgram& program,\n'
         '                                uint64_t pendingPipeline, bool nativeMemoryOnly,\n'
         '                                NativePicaRenderTarget& target);\n'
         '    Retuned::AsyncShaders::Runtime mRetunedAsync;')
    source = 'src/fast/backends/'
    (base / source / 'retuned_async_shaders.inc').write_text((assets / 'async_shaders.inc').read_text())
    draw = source + 'gfx_vulkan_pica_draw.cpp'
    edit(draw, 'bool GfxRenderingAPIVulkan::SubmitPicaDraw(',
         '#include "retuned_async_shaders.inc"\n\nbool GfxRenderingAPIVulkan::SubmitPicaDraw(')
    # The mode and the preparation queue are final here.
    edit(source + 'gfx_vulkan_lifecycle.cpp',
         '        unsigned(mGraphicsPipelineLibrariesEnabled), unsigned(mAllNativePipelinesUseLibraries));',
         '        unsigned(mGraphicsPipelineLibrariesEnabled), unsigned(mAllNativePipelinesUseLibraries));\n'
         '    ConfigureRetunedAsyncShaders(VulkanShaderCacheDirectory());')
    # Remember which pipeline the specialized attempt left pending.
    edit(draw,
         '        const GfxNativePicaDrawView* selectedDraw = &effectiveDraw;\n',
         '        const GfxNativePicaDrawView* selectedDraw = &effectiveDraw;\n'
         '        uint64_t retunedPendingPipeline = 0;\n')
    edit(draw,
         '            if (specializedPending) selectedPipeline = nullptr;\n'
         '        }\n',
         '            if (specializedPending) {\n'
         '                retunedPendingPipeline = selectedPipeline->Id.Value;\n'
         '                selectedPipeline = nullptr;\n'
         '            } else if (mRetunedAsync.Enabled && shaderVariant.FragmentOutputs.SceneDomainTransparentDepthOverlay) {\n'
         '                // The outline coverage pipeline of this draw is acquired after its uploads,\n'
         '                // where nothing can be left out any more: ask for it here, in the background.\n'
         '                auto& coverage = GetOrCreateNativePicaPipeline(\n'
         '                    effectiveDraw, shaderIt->second, shaderVariant.Reactive, shaderVariant.Domain,\n'
         '                    shaderVariant.RequestedFeatures, shaderVariant.AppliedFeatures, false, true, false,\n'
         '                    backgroundAcquisition, &specializedPending);\n'
         '                if (specializedPending) {\n'
         '                    retunedPendingPipeline = coverage.Id.Value;\n'
         '                    selectedPipeline = nullptr;\n'
         '                }\n'
         '            }\n'
         '        }\n')
    # The host's preparation screen stays up while draws are being left out:
    # the first picture it uncovers is a whole one. The limit of that phase stays.
    edit('include/fast/renderer3ds/pica_program_preparation.h',
         '    bool UpscalerReady = true;\n',
         '    bool UpscalerReady = true;\n'
         '    // ReTuned: draws left out so far while their pipelines were prepared.\n'
         '    uint64_t RetunedSkippedDraws = 0;\n')
    edit(source + 'gfx_vulkan.cpp',
         '    status.UpscalerReady = !mDlssPreparationPending.load();\n',
         '    status.UpscalerReady = !mDlssPreparationPending.load();\n'
         '    status.RetunedSkippedDraws = mRetunedAsync.SkippedTotal.load(std::memory_order_relaxed);\n')
    host = '../../tools/oot3d/native_game_runtime/'
    edit(host + 'oot3d_native_preparation_screen.h',
         '    void ObserveFrame(double milliseconds, Clock::time_point now) noexcept {',
         '    // drawsSkipped (ReTuned): the frame left draws out, so it is not a steady one yet.\n'
         '    void ObserveFrame(double milliseconds, Clock::time_point now, bool drawsSkipped = false) noexcept {')
    edit(host + 'oot3d_native_preparation_screen.h',
         '        mSteadyFrames = milliseconds < kSteadyFrameMilliseconds ? mSteadyFrames + 1U : 0U;',
         '        mSteadyFrames = milliseconds < kSteadyFrameMilliseconds && !drawsSkipped ? mSteadyFrames + 1U : 0U;')
    edit(host + 'oot3d_native_a32_window_frame.cpp',
         '  if (!preparationScreen.Done()) {\n'
         '    preparationScreen.ObserveFrame(\n'
         '        std::chrono::duration<double, std::milli>(completedFrameTime - lastCompletedFrameTime).count(),\n'
         '        completedFrameTime);\n',
         '  if (!preparationScreen.Done()) {\n'
         '    static uint64_t retunedSkippedSeen = 0;\n'
         '    const uint64_t retunedSkipped =\n'
         '        programPreparation != nullptr ? programPreparation->PreparationStatus().RetunedSkippedDraws : 0U;\n'
         '    preparationScreen.ObserveFrame(\n'
         '        std::chrono::duration<double, std::milli>(completedFrameTime - lastCompletedFrameTime).count(),\n'
         '        completedFrameTime, retunedSkipped != retunedSkippedSeen);\n'
         '    retunedSkippedSeen = retunedSkipped;\n')
    # Before the draw completes its program on the render thread: may it wait for a later frame?
    edit(draw,
         '        if (selectedPipeline == nullptr) {\n'
         '            const auto completionStart = std::chrono::steady_clock::now();\n',
         '        if (selectedPipeline == nullptr) {\n'
         '            if (RetunedSkipPendingDraw(draw, shaderIt->second, retunedPendingPipeline, nativeMemoryOnly,\n'
         '                                       renderTarget))\n'
         '                return true;\n'
         '            const auto completionStart = std::chrono::steady_clock::now();\n')
