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
    // Only background preparation leaves something to wait for, and only
    // NRI-owned pipelines are created there.
    if (choice.Enabled) {
        if (!mPreparationQueue) choice = {false, "no_queue"};
        else if (!mNriPicaPipelineBridge.OwnedDrawsEnabled()) choice = {false, "no_owned_draws"};
        else if (mNativePicaPreparationMode != NativePicaPreparationMode::Complete &&
                 mNativePicaPreparationMode != NativePicaPreparationMode::Hybrid)
            choice = {false, "mode"};
    }
    async.Enabled = choice.Enabled;
    std::fprintf(stderr, "RETUNED_ASYNC_SHADERS state=%s reason=%s deadline_ms=%lld\n", choice.Enabled ? "on" : "off",
                 choice.Reason, static_cast<long long>(Async::kDeadline.count()));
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
    Async::DrawFacts facts;
    facts.Pending = pendingPipeline != 0U || programPending;
    facts.NativeMemoryOnly = nativeMemoryOnly;
    facts.FragmentOperationMode = static_cast<uint8_t>(draw.FragmentOperationMode);
    facts.SceneDraw = draw.CompositionDomain == Renderer3ds::PicaCompositionDomain::Scene;
    facts.Layer = static_cast<uint8_t>(draw.Composition.Layer);
    facts.ColorWriteMask = static_cast<uint8_t>(draw.ColorWriteMask);
    facts.StencilWrites = draw.Stencil.Enabled && draw.Stencil.WriteMask != 0U;
    facts.NativeProjectedShadow = draw.Composition.NativeProjectedShadow;
    // Any other target (a picture rendered for a menu, the lower screen) may
    // be sampled long after this frame; the top screen is redrawn every frame.
    facts.MainSceneTarget = Oot3d::IsNativeTopScreenTarget({draw.FramebufferWidth, draw.FramebufferHeight});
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
    const uint64_t programKey = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(&program)) | 1ULL << 63U;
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
