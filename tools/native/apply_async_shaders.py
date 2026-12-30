"""Leave a draw out of the frame while its pipeline is prepared in the background."""
import hashlib
from pathlib import Path

# The plain Vulkan pipeline creation at the end of GetOrCreateNativePicaPipeline,
# which moves to RetunedCreateRawPipeline: replaced only if it is this text.
RAW_CREATION_SHA256 = '632a6b6606bb5fcaf77a3411f4f29359a3b3f9a24c0c3f41dc93297f2c01ae88'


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

    def replace_block(name, first, last, digest, after):
        """The text from first to last inclusive, whose content must hash to digest."""
        path = base / name
        source = path.read_text()
        if after in source:
            return
        if source.count(first) != 1 or source.count(last) != 1:
            raise ValueError('Async shader context changed: ' + name)
        start = source.index(first)
        end = source.index(last) + len(last)
        if end <= start or hashlib.sha256(source[start:end].encode()).hexdigest() != digest:
            raise ValueError('Async shader context changed: ' + name)
        path.write_text(source[:start] + after + source[end:])

    (base / 'include/fast/renderer3ds/retuned_async_shaders.h').write_text((assets / 'async_shaders.h').read_text())
    header = 'include/fast/backends/gfx_vulkan.h'
    # Not next to another ReTuned include: each patch finds its own insertion intact when applied again.
    (base / 'include/fast/renderer3ds/retuned_async_raw_jobs.h').write_text(
        (assets / 'async_raw_jobs.h').read_text())
    edit(header, '#include <optional>',
         '#include <optional>\n#include "fast/renderer3ds/retuned_async_shaders.h"\n'
         '#include "fast/renderer3ds/retuned_async_raw_jobs.h"')
    edit(header,
         '    NativePicaPreparationMode mNativePicaPreparationMode = NativePicaPreparationMode::Synchronous;',
         '    NativePicaPreparationMode mNativePicaPreparationMode = NativePicaPreparationMode::Synchronous;\n'
         '    void ConfigureRetunedAsyncShaders(const std::filesystem::path& cacheDirectory);\n'
         '    bool RetunedSkipPendingDraw(const GfxNativePicaDrawView& draw, const NativePicaShaderProgram& program,\n'
         '                                uint64_t pendingPipeline, bool nativeMemoryOnly,\n'
         '                                NativePicaRenderTarget& target);\n'
         '    [[nodiscard]] Retuned::AsyncShaders::DrawFacts RetunedDrawFacts(\n'
         '        const GfxNativePicaDrawView& draw, bool nativeMemoryOnly) const;\n'
         '    // The path without owned draws: plain Vulkan pipelines made in the background.\n'
         '    struct RetunedRawPipelineDescription {\n'
         '        std::vector<VkVertexInputBindingDescription> Bindings;\n'
         '        std::vector<VkVertexInputAttributeDescription> Attributes;\n'
         '        Renderer3ds::NriPicaGraphicsPipelineDesc State; // its views stay empty\n'
         '        VkPrimitiveTopology Topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;\n'
         '        VkShaderModule VertexShader = VK_NULL_HANDLE;\n'
         '        VkShaderModule FragmentShader = VK_NULL_HANDLE;\n'
         '        VkPipelineLayout Layout = VK_NULL_HANDLE;\n'
         '        VkRenderPass RenderPass = VK_NULL_HANDLE; // unused with dynamic rendering\n'
         '        bool DynamicRendering = false;\n'
         '        VkFormat DepthFormat = VK_FORMAT_UNDEFINED;\n'
         '        VkPipelineCache Cache = VK_NULL_HANDLE;\n'
         '    };\n'
         '    struct RetunedRawPipelineResult {\n'
         '        VkPipeline Pipeline = VK_NULL_HANDLE;\n'
         '        VkResult Code = VK_SUCCESS;\n'
         '    };\n'
         '    static uint64_t RetunedProgramKey(const NativePicaShaderProgram& program) noexcept;\n'
         '    [[nodiscard]] Retuned::AsyncShaders::Reason RetunedRawDrawReason(\n'
         '        const GfxNativePicaDrawView& draw, bool nativeMemoryOnly) const;\n'
         '    void RetunedCountRawBlock(Retuned::AsyncShaders::Reason reason, uint64_t blocksBefore);\n'
         '    std::vector<uint32_t> RetunedCompileRawFragment(std::string_view source);\n'
         '    void RetunedPrepareRawFragment(NativePicaProgramPreparation& preparation);\n'
         '    void RetunedAdoptRawFragment(NativePicaShaderProgram& shader, NativePicaProgramPreparation& preparation);\n'
         '    std::vector<uint32_t> RetunedTakeRawFragment(\n'
         '        const GfxNativePicaDrawView& draw, NativePicaShaderProgram& shader);\n'
         '    [[nodiscard]] RetunedRawPipelineDescription RetunedDescribeRawPipeline(\n'
         '        const GfxNativePicaDrawView& draw, const NativePicaShaderProgram& shader,\n'
         '        const Renderer3ds::NriPicaGraphicsPipelineDesc& state,\n'
         '        std::vector<VkVertexInputBindingDescription> bindings,\n'
         '        std::vector<VkVertexInputAttributeDescription> attributes) const;\n'
         '    static VkResult RetunedCreateRawPipeline(\n'
         '        VkDevice device, const RetunedRawPipelineDescription& description, VkPipeline& pipeline);\n'
         '    bool RetunedPollRawPipeline(Renderer3ds::PicaDevicePipelineRecord& record, bool mayWait, bool* pending);\n'
         '    bool RetunedRequestRawPipeline(\n'
         '        const GfxNativePicaDrawView& draw, NativePicaShaderProgram& shader,\n'
         '        Renderer3ds::PicaDevicePipelineRecord& record, const Renderer3ds::NriPicaGraphicsPipelineDesc& state,\n'
         '        const std::vector<VkVertexInputBindingDescription>& bindings,\n'
         '        const std::vector<VkVertexInputAttributeDescription>& attributes, bool mayWait, bool* pending);\n'
         '    void RetunedGraceForProgram(const Renderer3ds::PicaPreparationTask& task);\n'
         '    void RetunedStopRawAsync();\n'
         '    void RetunedResetRawAsync(bool programs);\n'
         '    Retuned::AsyncShaders::GraceBudget mRetunedGrace;\n'
         '    // Keys: pipeline record ids; program nodes of the shader caches.\n'
         '    Retuned::AsyncShaders::RawJobs<RetunedRawPipelineResult, Renderer3ds::PicaPreparationQueue>\n'
         '        mRetunedRawPipelines;\n'
         '    Retuned::AsyncShaders::RawJobs<std::vector<uint32_t>, Renderer3ds::PicaPreparationQueue>\n'
         '        mRetunedRawFragments;\n'
         '    Retuned::AsyncShaders::Runtime mRetunedAsync;')
    # What a program preparation may also resolve, and where the program keeps it
    # until its modules are created.
    edit(header,
         '        std::string CompileError;\n'
         '        std::shared_ptr<Renderer3ds::PicaPreparationTask> Task;\n',
         '        std::string CompileError;\n'
         '        // ReTuned: the combined-sampler fragment program of a plain Vulkan pipeline.\n'
         '        bool RetunedRawFragment = false;\n'
         '        bool RetunedRawFragmentFailed = false;\n'
         '        std::string RetunedRawFragmentSource;\n'
         '        std::vector<uint32_t> RetunedRawFragmentSpirv;\n'
         '        std::shared_ptr<Renderer3ds::PicaPreparationTask> Task;\n')
    edit(header,
         '        std::shared_ptr<NativePicaProgramPreparation> Preparation;\n',
         '        std::shared_ptr<NativePicaProgramPreparation> Preparation;\n'
         '        // ReTuned: compiled in the background, consumed when the modules are created.\n'
         '        std::vector<uint32_t> RetunedRawFragmentSpirv;\n')
    edit(header,
         '        NativePicaPipelineAcquisition acquisition = NativePicaPipelineAcquisition::Blocking,\n'
         '        bool* pending = nullptr);',
         '        NativePicaPipelineAcquisition acquisition = NativePicaPipelineAcquisition::Blocking,\n'
         '        bool* pending = nullptr,\n'
         '        // ReTuned: with Background and pending, a plain Vulkan pipeline may be created by a\n'
         '        // preparation thread too; set only for a draw that may be left out of the frame.\n'
         '        bool retunedRawBackground = false);')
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
         '            RetunedCountRawBlock(retunedRawReason, retunedRawBlocksBefore);\n'
         '            if (specializedPending) {\n'
         '                retunedPendingPipeline = selectedPipeline->Id.Value;\n'
         '                selectedPipeline = nullptr;\n'
         '                if (retunedRawBackground && shaderVariant.FragmentOutputs.SceneDomainTransparentDepthOverlay) {\n'
         '                    // Without owned draws: its outline coverage pipeline at the same time.\n'
         '                    bool retunedCoveragePending = false;\n'
         '                    (void)GetOrCreateNativePicaPipeline(\n'
         '                        effectiveDraw, shaderIt->second, shaderVariant.Reactive, shaderVariant.Domain,\n'
         '                        shaderVariant.RequestedFeatures, shaderVariant.AppliedFeatures, false, true, false,\n'
         '                        backgroundAcquisition, &retunedCoveragePending, retunedRawBackground);\n'
         '                }\n'
         '            } else if (mRetunedAsync.Enabled && (!mRetunedAsync.RawVulkan || retunedRawBackground) &&\n'
         '                       shaderVariant.FragmentOutputs.SceneDomainTransparentDepthOverlay) {\n'
         '                // The outline coverage pipeline of this draw is acquired after its uploads,\n'
         '                // where nothing can be left out any more: ask for it here, in the background.\n'
         '                // (Without owned draws only for a draw that may be left out: any other\n'
         '                // would create it here, on this thread, instead of there.)\n'
         '                auto& coverage = GetOrCreateNativePicaPipeline(\n'
         '                    effectiveDraw, shaderIt->second, shaderVariant.Reactive, shaderVariant.Domain,\n'
         '                    shaderVariant.RequestedFeatures, shaderVariant.AppliedFeatures, false, true, false,\n'
         '                    backgroundAcquisition, &specializedPending, retunedRawBackground);\n'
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

    # ---- Without owned draws (no NRI interop): every pipeline is a plain Vulkan one. ----
    pipelines = source + 'gfx_vulkan_pica_pipelines.cpp'
    # May the draw be left out? Decided before its program is looked up: a draw that may not
    # prepares on this thread, never by way of a low-priority thread it then waits for.
    edit(draw,
         '        auto shaderIt = nativeShaderCache.find(shaderKey);\n'
         '        if (shaderIt == nativeShaderCache.end()) {\n',
         '        const auto retunedRawReason = RetunedRawDrawReason(draw, nativeMemoryOnly);\n'
         '        const bool retunedRawBackground = retunedRawReason == Retuned::AsyncShaders::Reason::Eligible;\n'
         '        const uint64_t retunedRawBlocksBefore = mRetunedAsync.RawBlocks;\n'
         '        double retunedRawInlineMilliseconds = 0.0;\n'
         '        auto shaderIt = nativeShaderCache.find(shaderKey);\n'
         '        if (shaderIt == nativeShaderCache.end()) {\n')
    edit(draw,
         '            if (preparation->ResolveVertex || preparation->Nri) {\n'
         '                if (mPreparationQueue) {\n',
         '            if (preparation->ResolveVertex || preparation->Nri) {\n'
         '                if (retunedRawBackground) {\n'
         '                    // Its plain Vulkan pipeline needs the combined-sampler fragment program.\n'
         '                    preparation->RetunedRawFragment = true;\n'
         '                    preparation->RetunedRawFragmentSource = std::string(effectiveDraw.FragmentShaderSource);\n'
         '                }\n'
         '                if (mRetunedAsync.Enabled && mRetunedAsync.RawVulkan && !retunedRawBackground) {\n'
         '                    const auto retunedInlineStart = std::chrono::steady_clock::now();\n'
         '                    PrepareNativePicaProgram(*preparation);\n'
         '                    retunedRawInlineMilliseconds = std::chrono::duration<double, std::milli>(\n'
         '                        std::chrono::steady_clock::now() - retunedInlineStart).count();\n'
         '                    ++mRetunedAsync.RawBlocks;\n'
         '                } else if (mPreparationQueue) {\n')
    edit(draw,
         '                    ++mNativePicaPreparationCounters.ProgramTasks;\n',
         '                    ++mNativePicaPreparationCounters.ProgramTasks;\n'
         '                    if (retunedRawBackground) RetunedGraceForProgram(*preparation->Task);\n')
    edit(draw,
         '                shaderVariant.AppliedFeatures, true, false, false,\n'
         '                backgroundAcquisition, &specializedPending);\n',
         '                shaderVariant.AppliedFeatures, true, false, false,\n'
         '                backgroundAcquisition, &specializedPending, retunedRawBackground);\n')
    edit(pipelines,
         '    const auto fragment = ResolveNativePicaShaderSpirv(draw.FragmentShaderSource,\n'
         '        Oot3d::PicaAotShaderStage::Fragment, false, "native_pica_fallback.frag");\n',
         '    const auto fragment = RetunedTakeRawFragment(draw, shader);\n')
    # After the vertex program, before the task may return for want of an NRI contract.
    edit(pipelines,
         '        preparation.VertexSource = "!";\n'
         '        return;\n'
         '    }\n',
         '        preparation.VertexSource = "!";\n'
         '        return;\n'
         '    }\n'
         '    RetunedPrepareRawFragment(preparation);\n')
    edit(pipelines,
         '    if (preparation->ResolveVertex) shader.NriVertexSpirv = std::move(preparation->VertexSpirv);\n',
         '    if (preparation->ResolveVertex) shader.NriVertexSpirv = std::move(preparation->VertexSpirv);\n'
         '    RetunedAdoptRawFragment(shader, *preparation);\n')
    edit(pipelines,
         '    NativePicaPipelineAcquisition acquisition, bool* pending) {\n'
         '    if (pending != nullptr) *pending = false;\n',
         '    NativePicaPipelineAcquisition acquisition, bool* pending, bool retunedRawBackground) {\n'
         '    if (pending != nullptr) *pending = false;\n'
         '    // ReTuned: the caller can leave its draw out while a preparation thread works.\n'
         '    const bool retunedMayWait = retunedRawBackground && pending != nullptr && !requireVulkan &&\n'
         '        acquisition == NativePicaPipelineAcquisition::Background;\n')
    # A job of this record: adopt its pipeline, wait for it, or go on leaving the draw out.
    edit(pipelines,
         '        (!requireVulkan && mNriPicaPipelineBridge.OwnedPipelineReady(record.Id))) {\n'
         '        return record;\n'
         '    }\n',
         '        (!requireVulkan && mNriPicaPipelineBridge.OwnedPipelineReady(record.Id))) {\n'
         '        return record;\n'
         '    }\n'
         '    if (RetunedPollRawPipeline(record, retunedMayWait, pending)) return record;\n')
    # Where the plain Vulkan pipeline is needed: hand it to a preparation thread if the draw
    # can be left out. Not joined to the call of EnsureNativePicaVulkanShaderModules below:
    # the ReFramed renderer port, applied after this one, puts its check in front of that call.
    edit(pipelines,
         '    if (acquisition == NativePicaPipelineAcquisition::Libraries) return record;\n\n',
         '    if (acquisition == NativePicaPipelineAcquisition::Libraries) return record;\n\n'
         '    if (RetunedRequestRawPipeline(draw, shader, record, resolvedState, bindings, attributes, retunedMayWait,\n'
         '                                  pending))\n'
         '        return record;\n'
         '    ++mRetunedAsync.RawBlocks;\n')
    # The creation itself: one function for this thread and for a preparation thread.
    replace_block(
        pipelines,
        '    const VkPipelineShaderStageCreateInfo stages[] = {\n',
        '    record.Vulkan = pipeline;\n'
        '    ++mNativePicaVulkanPipelineCreations;\n'
        '    return record;\n'
        '}\n',
        RAW_CREATION_SHA256,
        '    const auto retunedDescription = RetunedDescribeRawPipeline(\n'
        '        draw, shader, resolvedState, std::move(bindings), std::move(attributes));\n'
        '    VkPipeline pipeline = VK_NULL_HANDLE;\n'
        '    CheckNativeVk(RetunedCreateRawPipeline(mDevice, retunedDescription, pipeline),\n'
        '                  "vkCreateGraphicsPipelines(native PICA)");\n'
        '    record.Vulkan = pipeline;\n'
        '    ++mNativePicaVulkanPipelineCreations;\n'
        '    return record;\n'
        '}\n')
    # No preparation thread may hold what these destroy, and no job outlives its key.
    edit(source + 'gfx_vulkan_resources.cpp',
         'void GfxRenderingAPIVulkan::DestroyNativePicaPipelines() {\n',
         'void GfxRenderingAPIVulkan::DestroyNativePicaPipelines() {\n'
         '    RetunedResetRawAsync(false);\n')
    edit(source + 'gfx_vulkan_pica.cpp',
         'void GfxRenderingAPIVulkan::DestroyNativePicaShaderResources() {\n'
         '    EndNativePicaRenderPass();\n',
         'void GfxRenderingAPIVulkan::DestroyNativePicaShaderResources() {\n'
         '    EndNativePicaRenderPass();\n'
         '    RetunedResetRawAsync(true);\n')
    # Leaving must not take the time of every compile still queued.
    edit(source + 'gfx_vulkan_lifecycle.cpp',
         '        // Preparation still running finishes first: what it creates belongs\n',
         '        RetunedStopRawAsync();\n'
         '        // Preparation still running finishes first: what it creates belongs\n')
    # What the device offers, for the RETUNED_RENDER_PATH line.
    edit(source + 'gfx_vulkan_device.cpp',
         '        unsigned(driverProperties.driverID), libraryPolicy.Reason);\n',
         '        unsigned(driverProperties.driverID), libraryPolicy.Reason);\n'
         '    {\n'
         '        auto& retunedPath = mRetunedAsync.RenderPath;\n'
         '        retunedPath.ApiVersion = deviceProperties.apiVersion;\n'
         '        retunedPath.DriverId = static_cast<uint32_t>(driverProperties.driverID);\n'
         '        retunedPath.DriverName = Retuned::AsyncShaders::BoundedText(\n'
         '            driverProperties.driverName, sizeof(driverProperties.driverName));\n'
         '        retunedPath.DriverInfo = Retuned::AsyncShaders::BoundedText(\n'
         '            driverProperties.driverInfo, sizeof(driverProperties.driverInfo));\n'
         '        retunedPath.Sync2Extension = hasSynchronization2Extension;\n'
         '        retunedPath.Sync2Feature = synchronization2.synchronization2 == VK_TRUE;\n'
         '        retunedPath.Sync2Enabled = mSynchronization2Enabled;\n'
         '        retunedPath.DynamicRenderingExtension = hasDynamicRenderingExtension;\n'
         '        retunedPath.DynamicRenderingFeature = dynamicRendering.dynamicRendering == VK_TRUE;\n'
         '        retunedPath.DynamicRenderingEnabled = mDynamicRenderingEnabled;\n'
         '        retunedPath.LibrariesSupported = librarySupported;\n'
         '        retunedPath.LibrariesRequested = libraryPolicy.Requested;\n'
         '        retunedPath.LibrariesEnabled = libraryPolicy.Enabled;\n'
         '    }\n')

    # ---- st5: a canonical replay of a guest frame may leave draws out like a presented one. ----
    # Only the NativeFrame execution (the per-frame background replay, which writes no guest memory)
    # sets the flag; a DependencyFlush (draws before a guest raw TextureCopy) keeps blocking.
    # A flush guarantees only its own draws, not earlier replayed ones (review note, st5).
    edit('include/fast/renderer3ds/pica_composition.h',
         '    PicaCompositionPurpose Purpose = PicaCompositionPurpose::Presentation;\n',
         '    PicaCompositionPurpose Purpose = PicaCompositionPurpose::Presentation;\n'
         '    // ReTuned: a NativeMemory sequence that no guest read-back waits for (a NativeFrame replay).\n'
         '    bool RetunedCanonicalReplay = false;\n')
    edit(host + 'oot3d_native_pica_presentation_scheduler.cpp',
         '                        : Oot3d::Renderer::PicaCompositionPurpose::NativeMemory,\n',
         '                        : Oot3d::Renderer::PicaCompositionPurpose::NativeMemory,\n'
         '                .RetunedCanonicalReplay =\n'
         '                    kind == Oot3dPicaPresentationExecutionKind::NativeFrame,\n')
    # Set with the schedule, on every successful publish (a sequence that does not say so is false),
    # so it can never describe a sequence other than the one being drawn.
    edit(draw,
         '        mNativePicaCompositionSchedule = std::move(compiled);\n',
         '        mNativePicaCompositionSchedule = std::move(compiled);\n'
         '        mRetunedAsync.CanonicalReplay = sequence.RetunedCanonicalReplay;\n')
