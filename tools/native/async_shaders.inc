// ReTuned: draws that would freeze the frame for a pipeline still being
// prepared are left out until it is ready (policy: retuned_async_shaders.h).

// Device initialization, once the preparation mode and its queue are known.
void GfxRenderingAPIVulkan::ConfigureRetunedAsyncShaders(const std::filesystem::path& cacheDirectory) {
    namespace Async = Retuned::AsyncShaders;
    auto& async = mRetunedAsync;
    async.Pending.Clear();
    async.Stats = {};
#ifdef __ANDROID__
    constexpr bool platformDefault = true;
#else
    constexpr bool platformDefault = false;
#endif
    std::error_code ignored;
    const bool marker = !cacheDirectory.empty() &&
        std::filesystem::exists(cacheDirectory / Async::kSwitchOffName, ignored);
    auto choice = Async::ResolveSwitch(std::getenv("RETUNED_ASYNC_SHADERS"), marker, platformDefault);
    // Only background preparation leaves something to wait for.
    if (choice.Enabled) {
        if (!mPreparationQueue) choice = {false, "no_queue"};
        else if (mNativePicaPreparationMode != NativePicaPreparationMode::Complete &&
                 mNativePicaPreparationMode != NativePicaPreparationMode::Hybrid)
            choice = {false, "mode"};
    }
    async.Enabled = choice.Enabled;
    // Without owned draws every pipeline is a plain Vulkan one: those are
    // created by the jobs below instead of the interop layer's.
    async.RawVulkan = !mNriPicaPipelineBridge.OwnedDrawsEnabled();
    async.RawBlocks = 0;
    async.Stopping.store(false, std::memory_order_relaxed);
    std::fprintf(stderr, "RETUNED_ASYNC_SHADERS state=%s reason=%s deadline_ms=%lld path=%s\n",
                 choice.Enabled ? "on" : "off", choice.Reason, static_cast<long long>(Async::kDeadline.count()),
                 async.RawVulkan ? "raw_vulkan" : "nri_owned");
    // Why this device draws the way it does (release builds drop the engine's own notes).
    try {
        const char* bridgeSwitch = std::getenv("OOT3D_GRAPHICS_NRI_PICA_PIPELINES");
        const bool bridgeOff = bridgeSwitch != nullptr && std::string_view(bridgeSwitch) == "0";
        const bool bridge = mNriPicaPipelineBridge.Available();
        const char* drawSwitch = std::getenv("OOT3D_GRAPHICS_NRI_PICA_DRAWS");
        const bool drawsOff = drawSwitch != nullptr && std::string_view(drawSwitch) == "0";
        const std::string_view bridgeReason = bridgeOff ? std::string_view("disabled by environment")
            : !bridge ? std::string_view(mNriPicaPipelineBridge.UnavailableReason())
            : !async.RawVulkan ? std::string_view()
            : drawsOff ? std::string_view("owned draws disabled by environment")
            : std::string_view("owned draws unavailable");
        const bool interop = mNriInterop.Available();
        std::fprintf(stderr, "%s\n", Async::FormatRenderPath(
            async.RenderPath, async.RawVulkan, interop,
            interop ? std::string_view() : std::string_view(mNriInterop.UnavailableReason()), bridge, bridgeReason).c_str());
    } catch (...) {
    }
}

// What the policy needs to know of a draw (Pending is the caller's).
Retuned::AsyncShaders::DrawFacts GfxRenderingAPIVulkan::RetunedDrawFacts(
    const GfxNativePicaDrawView& draw, bool nativeMemoryOnly) const {
    Retuned::AsyncShaders::DrawFacts facts;
    facts.NativeMemoryOnly =
        Retuned::AsyncShaders::WaitsForGuestMemory(nativeMemoryOnly, mRetunedAsync.CanonicalReplay);
    facts.FragmentOperationMode = static_cast<uint8_t>(draw.FragmentOperationMode);
    facts.SceneDraw = draw.CompositionDomain == Renderer3ds::PicaCompositionDomain::Scene;
    facts.Layer = static_cast<uint8_t>(draw.Composition.Layer);
    facts.ColorWriteMask = static_cast<uint8_t>(draw.ColorWriteMask);
    facts.StencilWrites = draw.Stencil.Enabled && draw.Stencil.WriteMask != 0U;
    facts.NativeProjectedShadow = draw.Composition.NativeProjectedShadow;
    // Any other target (a picture rendered for a menu, the lower screen) may
    // be sampled long after this frame; the top screen is redrawn every frame.
    facts.MainSceneTarget = Oot3d::IsNativeTopScreenTarget({draw.FramebufferWidth, draw.FramebufferHeight});
    return facts;
}

// Render thread, where a draw found neither its specialized pipeline nor an
// always-available one. True: the draw is left out of this frame. Everything
// SubmitPicaDraw did before (composition order, textures, the render target
// and its anchors, temporal history) stays as for a drawn draw; nothing of
// what follows (geometry, uniforms, descriptors, the scene record) has begun.
bool GfxRenderingAPIVulkan::RetunedSkipPendingDraw(
    const GfxNativePicaDrawView& draw, const NativePicaShaderProgram& program, uint64_t pendingPipeline,
    bool nativeMemoryOnly, NativePicaRenderTarget& target) {
    namespace Async = Retuned::AsyncShaders;
    auto& async = mRetunedAsync;
    if (!async.Enabled) return false;
    const bool programPending = pendingPipeline == 0U && program.Preparation != nullptr &&
        mNativePicaPreparationMode != NativePicaPreparationMode::Uber;
    auto facts = RetunedDrawFacts(draw, nativeMemoryOnly);
    facts.Pending = pendingPipeline != 0U || programPending;
    const auto reason = Async::Classify(facts);
    if (reason != Async::Reason::Eligible) {
        if (facts.Pending) {
            ++async.Stats.IneligibleBlocks;
            ++async.Stats.Ineligible[static_cast<size_t>(reason)];
        }
        return false;
    }
    // Distinct key spaces: pipeline ids count up from one, programs are heap
    // nodes of the shader caches (stable while they exist).
    const uint64_t programKey = RetunedProgramKey(program) | 1ULL << 63U;
    const uint64_t key = pendingPipeline != 0U ? pendingPipeline & ~(1ULL << 63U) : programKey;
    if (async.Pending.Observe(key, pendingPipeline != 0U ? programKey : 0U, std::chrono::steady_clock::now(),
                              mFrameCounter) == Async::Decision::Block) {
        ++async.Stats.DeadlineBlocks;
        return false;
    }
    ++async.Stats.SkippedDraws;
    async.SkippedTotal.fetch_add(1U, std::memory_order_relaxed);
    // What later passes of this frame read from a drawn world draw: that the
    // target has a world (grass), and the camera it was drawn with.
    if (draw.Composition.Layer == Renderer3ds::PicaCompositionLayer::OpaqueWorld) {
        if (mInteractiveGrassProviderPlan.Valid()) mGrassWorldTargetsThisFrame.insert(target.Key);
        if (draw.LightBinding.WorldToView) target.SampleView.Observe(mFrameCounter, *draw.LightBinding.WorldToView);
        if (const auto projection = Oot3d::DecodePicaPerspectiveProjection(draw.VertexUniformBytes))
            target.SampleProjection.Observe(mFrameCounter, *projection);
    }
    return true;
}

// ---- The path without owned draws: every pipeline through plain Vulkan ----
// (jobs: retuned_async_raw_jobs.h). Nothing below runs while RawVulkan is
// unset or the mode is off, except the one shared pipeline creation.

uint64_t GfxRenderingAPIVulkan::RetunedProgramKey(const NativePicaShaderProgram& program) noexcept {
    // A node of a shader cache: stable until the caches are cleared.
    return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(&program));
}

// Render thread, every draw, before its program is looked up: may this draw
// be left out while its program and pipeline are made in the background? One
// that may not gets them made on this thread at once, never by way of a
// low-priority thread it would then have to wait for. NotPending: this path
// is not in use.
Retuned::AsyncShaders::Reason GfxRenderingAPIVulkan::RetunedRawDrawReason(
    const GfxNativePicaDrawView& draw, bool nativeMemoryOnly) const {
    namespace Async = Retuned::AsyncShaders;
    if (!mRetunedAsync.Enabled || !mRetunedAsync.RawVulkan) return Async::Reason::NotPending;
    auto facts = RetunedDrawFacts(draw, nativeMemoryOnly);
    facts.Pending = true;
    return Async::Classify(facts);
}

// After a draw's first pipeline request: it made the render thread work or
// wait although the mode is on, because the draw may not be left out.
void GfxRenderingAPIVulkan::RetunedCountRawBlock(Retuned::AsyncShaders::Reason reason, uint64_t blocksBefore) {
    namespace Async = Retuned::AsyncShaders;
    auto& async = mRetunedAsync;
    if (async.RawBlocks == blocksBefore || !async.Enabled || !async.RawVulkan || reason == Async::Reason::Eligible ||
        reason == Async::Reason::NotPending)
        return;
    ++async.Stats.IneligibleBlocks;
    ++async.Stats.Ineligible[static_cast<size_t>(reason)];
}

// Preparation thread: a fragment program for a plain Vulkan pipeline, with
// its time for the statistics line. Empty while the renderer shuts down.
std::vector<uint32_t> GfxRenderingAPIVulkan::RetunedCompileRawFragment(std::string_view source) {
    auto& async = mRetunedAsync;
    if (async.Stopping.load(std::memory_order_relaxed)) return {};
    const auto start = std::chrono::steady_clock::now();
    auto spirv = ResolveNativePicaShaderSpirv(source, Oot3d::PicaAotShaderStage::Fragment, false,
                                              "native_pica_fallback.frag");
    async.Fragments.fetch_add(1U, std::memory_order_relaxed);
    async.FragmentMicroseconds.fetch_add(
        static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - start).count()), std::memory_order_relaxed);
    return spirv;
}

// Preparation thread (or the render thread completing the task): the
// combined-sampler fragment program a plain Vulkan pipeline needs, resolved
// exactly as EnsureNativePicaVulkanShaderModules resolves it.
void GfxRenderingAPIVulkan::RetunedPrepareRawFragment(NativePicaProgramPreparation& preparation) {
    if (!preparation.RetunedRawFragment) return;
    try {
        preparation.RetunedRawFragmentSpirv = RetunedCompileRawFragment(preparation.RetunedRawFragmentSource);
    } catch (const std::exception& exception) {
        preparation.RetunedRawFragmentFailed = true;
        std::fprintf(stderr, "RETUNED_RAW_ASYNC state=fragment_failed error=\"%s\"\n",
                     Retuned::AsyncShaders::QuotedLogText(exception.what(), 200).c_str());
    }
    preparation.RetunedRawFragmentSource.clear();
}

// Render thread, adopting a finished program preparation.
void GfxRenderingAPIVulkan::RetunedAdoptRawFragment(
    NativePicaShaderProgram& shader, NativePicaProgramPreparation& preparation) {
    if (!preparation.RetunedRawFragment) return;
    // A failure is not retried in the background: the draw compiles it
    // itself and reports the error as it always did.
    if (preparation.RetunedRawFragmentFailed || preparation.RetunedRawFragmentSpirv.empty())
        mRetunedRawFragments.MarkFailed(RetunedProgramKey(shader));
    else
        shader.RetunedRawFragmentSpirv = std::move(preparation.RetunedRawFragmentSpirv);
}

// Render thread, creating the modules of a program: its fragment program
// from the background if it was (or is being) compiled there, otherwise
// compiled here as before. Never compiles a program a job is compiling.
std::vector<uint32_t> GfxRenderingAPIVulkan::RetunedTakeRawFragment(
    const GfxNativePicaDrawView& draw, NativePicaShaderProgram& shader) {
    namespace Async = Retuned::AsyncShaders;
    if (mPreparationQueue && mRetunedRawFragments.Size() != 0U) {
        const uint64_t key = RetunedProgramKey(shader);
        std::vector<uint32_t> spirv;
        if (mRetunedRawFragments.Poll(key, spirv) == Async::RawJobState::Pending) {
            ++mRetunedAsync.RawBlocks;
            if (mRetunedRawFragments.Complete(*mPreparationQueue, key, spirv) != Async::RawJobState::Ready)
                spirv.clear();
        }
        if (!spirv.empty()) shader.RetunedRawFragmentSpirv = std::move(spirv);
    }
    if (!shader.RetunedRawFragmentSpirv.empty()) {
        // Used once: the modules keep what they need.
        auto spirv = std::move(shader.RetunedRawFragmentSpirv);
        shader.RetunedRawFragmentSpirv = {};
        return spirv;
    }
    ++mRetunedAsync.RawBlocks;
    return ResolveNativePicaShaderSpirv(draw.FragmentShaderSource, Oot3d::PicaAotShaderStage::Fragment, false,
                                        "native_pica_fallback.frag");
}

// Everything vkCreateGraphicsPipelines reads, owned, so that a preparation
// thread can create the pipeline after the draw that asked for it is gone.
GfxRenderingAPIVulkan::RetunedRawPipelineDescription GfxRenderingAPIVulkan::RetunedDescribeRawPipeline(
    const GfxNativePicaDrawView& draw, const NativePicaShaderProgram& shader,
    const Renderer3ds::NriPicaGraphicsPipelineDesc& state, std::vector<VkVertexInputBindingDescription> bindings,
    std::vector<VkVertexInputAttributeDescription> attributes) const {
    RetunedRawPipelineDescription description;
    description.Bindings = std::move(bindings);
    description.Attributes = std::move(attributes);
    description.State = state;
    // Views of the caller's memory; a plain Vulkan pipeline uses none of them.
    description.State.VertexSpirv = {};
    description.State.FragmentSpirv = {};
    description.State.VertexBindings = {};
    description.State.VertexAttributes = {};
    description.Topology = ToNativeVkTopology(draw.Topology);
    description.VertexShader = shader.VertexShader;
    description.FragmentShader = shader.FragmentShader;
    description.Layout = mNativePicaPipelineLayout;
    description.DynamicRendering = mPicaDynamicRenderingScope.Available();
    description.RenderPass = description.DynamicRendering ? VK_NULL_HANDLE
        : ActivePicaAttachmentRequirements().NativeColorOnly() ? mNativePicaCanonicalRenderPass : mNativePicaRenderPass;
    description.DepthFormat = mDepthFormat;
    description.Cache = mPipelineCache;
    return description;
}

// Any thread. The one place a plain Vulkan PICA pipeline is created: every
// pointer in the create info is to this frame of the stack or into
// description, which the caller keeps alive for the call.
VkResult GfxRenderingAPIVulkan::RetunedCreateRawPipeline(
    VkDevice device, const RetunedRawPipelineDescription& description, VkPipeline& pipeline) {
    const auto& resolvedState = description.State;
    const VkPipelineShaderStageCreateInfo stages[] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_VERTEX_BIT, description.VertexShader, "main", nullptr},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_FRAGMENT_BIT, description.FragmentShader, "main", nullptr},
    };
    VkPipelineVertexInputStateCreateInfo vertexInput{
        VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vertexInput.vertexBindingDescriptionCount =
        static_cast<uint32_t>(description.Bindings.size());
    vertexInput.pVertexBindingDescriptions = description.Bindings.data();
    vertexInput.vertexAttributeDescriptionCount =
        static_cast<uint32_t>(description.Attributes.size());
    vertexInput.pVertexAttributeDescriptions = description.Attributes.data();
    VkPipelineInputAssemblyStateCreateInfo inputAssembly{
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    inputAssembly.topology = description.Topology;
    VkPipelineViewportStateCreateInfo viewport{
        VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rasterization{
        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.lineWidth = 1.0F;
    rasterization.cullMode = resolvedState.CullMode;
    rasterization.frontFace = resolvedState.FrontFace;
    VkPipelineMultisampleStateCreateInfo multisample{
        VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = resolvedState.Samples;
    multisample.alphaToCoverageEnable = resolvedState.AlphaToCoverage;
    VkPipelineDepthStencilStateCreateInfo depthStencil{
        VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depthStencil.depthTestEnable = resolvedState.DepthTest;
    depthStencil.depthWriteEnable = resolvedState.DepthWrite;
    depthStencil.depthCompareOp = resolvedState.DepthCompare;
    depthStencil.stencilTestEnable = resolvedState.StencilTest;
    depthStencil.front = resolvedState.FrontStencil;
    depthStencil.back = resolvedState.BackStencil;
    const auto& colorAttachments = resolvedState.Colors;
    const uint32_t colorAttachmentCount = resolvedState.ColorAttachmentCount;
    VkPipelineColorBlendStateCreateInfo colorBlend{
        VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    colorBlend.logicOpEnable = resolvedState.LogicOpEnabled;
    colorBlend.logicOp = resolvedState.LogicOp;
    colorBlend.attachmentCount = colorAttachmentCount;
    colorBlend.pAttachments = colorAttachments.data();
    const VkDynamicState dynamicStates[]{VK_DYNAMIC_STATE_VIEWPORT,
                                         VK_DYNAMIC_STATE_SCISSOR,
                                         VK_DYNAMIC_STATE_BLEND_CONSTANTS};
    VkPipelineDynamicStateCreateInfo dynamic{
        VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount =
        static_cast<uint32_t>(std::size(dynamicStates));
    dynamic.pDynamicStates = dynamicStates;
    VkGraphicsPipelineCreateInfo pipelineInfo{
        VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    pipelineInfo.stageCount = static_cast<uint32_t>(std::size(stages));
    pipelineInfo.pStages = stages;
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewport;
    pipelineInfo.pRasterizationState = &rasterization;
    pipelineInfo.pMultisampleState = &multisample;
    pipelineInfo.pDepthStencilState = &depthStencil;
    pipelineInfo.pColorBlendState = &colorBlend;
    pipelineInfo.pDynamicState = &dynamic;
    pipelineInfo.layout = description.Layout;
    const auto& renderingColorFormats = resolvedState.ColorFormats;
    VkPipelineRenderingCreateInfoKHR rendering{
        VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR};
    if (description.DynamicRendering) {
        rendering.colorAttachmentCount = colorAttachmentCount;
        rendering.pColorAttachmentFormats =
            renderingColorFormats.data();
        rendering.depthAttachmentFormat = description.DepthFormat;
        if (description.DepthFormat == VK_FORMAT_D16_UNORM_S8_UINT ||
            description.DepthFormat == VK_FORMAT_D24_UNORM_S8_UINT ||
            description.DepthFormat == VK_FORMAT_D32_SFLOAT_S8_UINT)
            rendering.stencilAttachmentFormat = description.DepthFormat;
        pipelineInfo.pNext = &rendering;
        pipelineInfo.renderPass = VK_NULL_HANDLE;
    } else {
        pipelineInfo.renderPass = description.RenderPass;
    }
    pipeline = VK_NULL_HANDLE;
    return vkCreateGraphicsPipelines(device, description.Cache, 1, &pipelineInfo, nullptr, &pipeline);
}

// Render thread, in GetOrCreateNativePicaPipeline once the record is known
// not to be ready. True: the record is settled for this call: its pipeline
// was adopted from a job, or the job is still at work and the caller may
// leave its draw out (*pending). False: there is no job (any more); the
// caller goes on as if there had never been one.
bool GfxRenderingAPIVulkan::RetunedPollRawPipeline(
    Renderer3ds::PicaDevicePipelineRecord& record, bool mayWait, bool* pending) {
    namespace Async = Retuned::AsyncShaders;
    auto& jobs = mRetunedRawPipelines;
    if (jobs.Size() == 0U || !mPreparationQueue) return false;
    const uint64_t key = record.Id.Value;
    RetunedRawPipelineResult result;
    auto state = jobs.Poll(key, result);
    if (state == Async::RawJobState::None) return false;
    if (state == Async::RawJobState::Pending) {
        if (mayWait) {
            *pending = true;
            return true;
        }
        // A draw that cannot be left out: the job's pipeline, never a second one.
        ++mRetunedAsync.RawBlocks;
        state = jobs.Complete(*mPreparationQueue, key, result);
    }
    if (state == Async::RawJobState::Ready && result.Pipeline != VK_NULL_HANDLE) {
        record.Vulkan = result.Pipeline;
        ++mNativePicaVulkanPipelineCreations;
        return true;
    }
    // Once per pipeline: the caller's own attempt follows and reports the error.
    std::fprintf(stderr, "RETUNED_RAW_ASYNC state=pipeline_failed pipeline=%llu result=%d\n",
                 static_cast<unsigned long long>(key), static_cast<int>(result.Code));
    jobs.MarkFailed(key);
    return false;
}

// Render thread, where a plain Vulkan pipeline has to be created. True: a
// preparation thread creates it (or first compiles the fragment program it
// needs) and the draw is left out meanwhile (*pending). False: the caller
// creates it now.
bool GfxRenderingAPIVulkan::RetunedRequestRawPipeline(
    const GfxNativePicaDrawView& draw, NativePicaShaderProgram& shader,
    Renderer3ds::PicaDevicePipelineRecord& record, const Renderer3ds::NriPicaGraphicsPipelineDesc& state,
    const std::vector<VkVertexInputBindingDescription>& bindings,
    const std::vector<VkVertexInputAttributeDescription>& attributes, bool mayWait, bool* pending) {
    namespace Async = Retuned::AsyncShaders;
    const auto& async = mRetunedAsync;
    if (!mayWait || !async.Enabled || !async.RawVulkan || !mPreparationQueue) return false;
    const uint64_t key = record.Id.Value;
    if (mRetunedRawPipelines.Failed(key)) return false;
    // A format the device cannot read from a vertex buffer: the caller
    // refuses the pipeline, as it does for any draw.
    for (const auto& attribute : attributes) {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(mPhysicalDevice, attribute.format, &properties);
        if ((properties.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT) == 0) return false;
    }
    if (shader.VertexShader == VK_NULL_HANDLE || shader.FragmentShader == VK_NULL_HANDLE) {
        // A vertex program that failed to compile: the caller reports it, as before.
        if (shader.NriVertexSpirv.empty()) return false;
        if (shader.RetunedRawFragmentSpirv.empty()) {
            // A program whose fragment program nobody compiled yet (it was
            // made for a draw that could not be left out, or needed no
            // preparation): compile it in the background too.
            const uint64_t program = RetunedProgramKey(shader);
            std::vector<uint32_t> spirv;
            auto compiled = mRetunedRawFragments.Poll(program, spirv);
            if (compiled == Async::RawJobState::None) {
                if (!mRetunedRawFragments.Request(*mPreparationQueue, program,
                        [this, source = std::string(draw.FragmentShaderSource)](std::vector<uint32_t>& output) {
                            try {
                                output = RetunedCompileRawFragment(source);
                            } catch (const std::exception& exception) {
                                std::fprintf(stderr, "RETUNED_RAW_ASYNC state=fragment_failed error=\"%s\"\n",
                                             Retuned::AsyncShaders::QuotedLogText(exception.what(), 200).c_str());
                                return false;
                            }
                            return !output.empty();
                        }))
                    return false;
                compiled = Async::RawJobState::Pending;
                if (mRetunedGrace.Wait(mFrameCounter, [&] { return mRetunedRawFragments.Done(program); }))
                    compiled = mRetunedRawFragments.Poll(program, spirv);
            }
            if (compiled == Async::RawJobState::Pending) {
                *pending = true;
                return true;
            }
            if (compiled != Async::RawJobState::Ready || spirv.empty()) return false;
            shader.RetunedRawFragmentSpirv = std::move(spirv);
        }
        // No compile left: two vkCreateShaderModule calls.
        EnsureNativePicaVulkanShaderModules(draw, shader);
    }
    const auto description = std::make_shared<const RetunedRawPipelineDescription>(
        RetunedDescribeRawPipeline(draw, shader, state, bindings, attributes));
    const VkDevice device = mDevice;
    // Cannot refuse: this record has not failed (checked above).
    (void)mRetunedRawPipelines.Request(*mPreparationQueue, key,
        [device, description](RetunedRawPipelineResult& result) {
            result.Code = RetunedCreateRawPipeline(device, *description, result.Pipeline);
            return result.Code == VK_SUCCESS && result.Pipeline != VK_NULL_HANDLE;
        });
    // From a warm cache it is there at once: draw it now. (If it failed, the
    // caller goes on to create it, with bindings and attributes untouched.)
    if (mRetunedGrace.Wait(mFrameCounter, [&] { return mRetunedRawPipelines.Done(key); }))
        return RetunedPollRawPipeline(record, mayWait, pending);
    *pending = true;
    return true;
}

// Render thread, right after a program was handed to a preparation thread
// for a draw that may be left out: it may come from the shader cache at once.
void GfxRenderingAPIVulkan::RetunedGraceForProgram(const Renderer3ds::PicaPreparationTask& task) {
    (void)mRetunedGrace.Wait(mFrameCounter, [&] { return task.Done(); });
}

// First step of the shutdown: nothing more is compiled for draws that will
// never come. Work under way is waited for.
void GfxRenderingAPIVulkan::RetunedStopRawAsync() {
    mRetunedAsync.Stopping.store(true, std::memory_order_relaxed);
    RetunedResetRawAsync(true);
}

// Render thread, before anything a job reads (shader modules, the pipeline
// layout, render passes) or produces is destroyed, and where the keys of
// jobs and of pending draws end (pipeline records, program nodes). Work not
// yet started is dropped, work under way is waited for, finished pipelines
// nobody adopted are destroyed.
void GfxRenderingAPIVulkan::RetunedResetRawAsync(bool programs) {
    if (mPreparationQueue) {
        mRetunedRawPipelines.Reset(*mPreparationQueue, [this](RetunedRawPipelineResult& result) {
            if (result.Pipeline != VK_NULL_HANDLE && mDevice != VK_NULL_HANDLE)
                vkDestroyPipeline(mDevice, result.Pipeline, nullptr);
            result.Pipeline = VK_NULL_HANDLE;
        });
        // A fragment job reads no device object; its key is a program node.
        if (programs) mRetunedRawFragments.Reset(*mPreparationQueue, [](std::vector<uint32_t>&) {});
    }
    mRetunedAsync.Pending.Clear();
}
