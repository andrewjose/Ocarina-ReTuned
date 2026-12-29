// ReTuned: one line every 30 s about frame pacing and shader waits
// (retuned_frame_stats.h), on the render thread at a frame boundary. The
// shutdown report of these counters is rarely reached on a phone.
void GfxRenderingAPIVulkan::RetunedFrameStatsTick() {
    auto& stats = mRetunedFrameStats;
    const auto now = std::chrono::steady_clock::now();
    const auto& async = mRetunedAsync.Stats;
    // mDrawCallCountThisFrame still counts the frame that just ended; a frame
    // whose every draw was left out is a game frame too.
    stats.Window.Frame(now, mDrawCallCountThisFrame != 0U || async.SkippedDraws != stats.SkippedAtFrame);
    stats.SkippedAtFrame = async.SkippedDraws;
    if (!stats.Window.Due(now)) return;
    const auto& counters = mNativePicaPreparationCounters;
    const auto count = [](uint64_t value) { return static_cast<unsigned long long>(value); };
    const uint64_t fragments = mRetunedAsync.Fragments.load(std::memory_order_relaxed);
    const uint64_t fragmentMicroseconds = mRetunedAsync.FragmentMicroseconds.load(std::memory_order_relaxed);
    if (stats.Window.Frames != 0U) {
        const auto& before = stats.Counters;
        const auto& asyncBefore = stats.Async;
        char unavailable[160] = "", ineligible[200] = "";
        size_t at = 0;
        for (size_t index = 0; index < counters.UberUnavailable.size() && at < sizeof(unavailable); ++index)
            at += static_cast<size_t>(std::snprintf(unavailable + at, sizeof(unavailable) - at, "%s%llu", index ? "/" : "",
                count(counters.UberUnavailable[index] - before.UberUnavailable[index])));
        at = 0;
        for (size_t index = 0; index < async.Ineligible.size() && at < sizeof(ineligible); ++index)
            at += static_cast<size_t>(std::snprintf(ineligible + at, sizeof(ineligible) - at, "%s%llu", index ? "/" : "",
                count(async.Ineligible[index] - asyncBefore.Ineligible[index])));
        const auto& rawAsync = mRetunedRawPipelines.Stats;
        const auto& rawAsyncBefore = stats.RawAsync;
        std::fprintf(stderr,
            "RETUNED_FRAME_STATS seconds=%.1f frames=%llu avg_ms=%.2f worst_ms=%.1f over50=%llu over100=%llu over250=%llu "
            "blocked_draws=%llu blocked_ms=%.1f max_blocked_ms=%.1f skipped_draws=%llu deadline_blocks=%llu "
            "ineligible_blocks=%llu pending_max_ms=%.0f uber_draws=%llu specialized_draws=%llu coverage_blocks=%llu "
            "raw_vulkan_pipelines=%llu raw_vulkan_blocks=%llu uber_link_ms=%.1f max_uber_link_ms=%.1f "
            "uber_unavailable=%s ineligible_by_reason=%s raw_async_requested=%llu raw_async_ready=%llu "
            "raw_async_failed=%llu raw_async_ms=%.1f raw_async_max_ms=%.1f raw_async_fragments=%llu "
            "raw_async_fragment_ms=%.1f raw_async_same_frame=%llu raw_async_grace_ms=%.1f\n",
            stats.Window.Seconds(now), count(stats.Window.Frames), stats.Window.AverageMilliseconds(),
            stats.Window.WorstMilliseconds, count(stats.Window.Over50), count(stats.Window.Over100),
            count(stats.Window.Over250), count(stats.Waits.BlockedDraws), stats.Waits.BlockedMilliseconds,
            stats.Waits.MaximumBlockedMilliseconds, count(async.SkippedDraws - asyncBefore.SkippedDraws),
            count(async.DeadlineBlocks - asyncBefore.DeadlineBlocks),
            count(async.IneligibleBlocks - asyncBefore.IneligibleBlocks),
            mRetunedAsync.Pending.TakeLongestMilliseconds(), count(counters.UberDraws - before.UberDraws),
            count(counters.SpecializedDraws - before.SpecializedDraws), count(stats.Waits.CoverageBlocks),
            count(mNativePicaVulkanPipelineCreations - stats.VulkanPipelines), count(stats.Waits.RawVulkanBlocks),
            counters.UberAcquireMilliseconds - before.UberAcquireMilliseconds,
            stats.Waits.MaximumUberLinkMilliseconds, unavailable, ineligible,
            count(rawAsync.Requested - rawAsyncBefore.Requested), count(rawAsync.Ready - rawAsyncBefore.Ready),
            count(rawAsync.Failed - rawAsyncBefore.Failed), rawAsync.Milliseconds - rawAsyncBefore.Milliseconds,
            rawAsync.MaximumMilliseconds, count(fragments - stats.RawFragments),
            static_cast<double>(fragmentMicroseconds - stats.RawFragmentMicroseconds) / 1000.0,
            count(mRetunedGrace.SameFrame - stats.GraceSameFrame), mRetunedGrace.Milliseconds - stats.GraceMilliseconds);
    }
    stats.RawFragments = fragments;
    stats.RawFragmentMicroseconds = fragmentMicroseconds;
    stats.GraceSameFrame = mRetunedGrace.SameFrame;
    stats.GraceMilliseconds = mRetunedGrace.Milliseconds;
    // Plain Vulkan pipelines made by preparation threads (time measured there).
    mRetunedRawPipelines.Stats.MaximumMilliseconds = 0.0;
    stats.RawAsync = mRetunedRawPipelines.Stats;
    stats.Counters = counters;
    stats.Async = async;
    stats.VulkanPipelines = mNativePicaVulkanPipelineCreations;
    stats.Waits = {};
    stats.Window.Reset(now);
}

// Device initialization, after every ReTuned module has settled: what this
// build does without being asked, and how its switches stand, in one line.
void GfxRenderingAPIVulkan::RetunedLogBuild(const std::filesystem::path& cacheDirectory) {
    const char* familyOff = mRetunedVertexFamily.OffReason.load();
    char family[48];
    if (familyOff != nullptr) std::snprintf(family, sizeof(family), "off:%s", familyOff);
    else std::snprintf(family, sizeof(family), "on:%zu", mRetunedVertexFamily.Artifacts.size());
    // Asked for, not achieved: the RETUNED_THREADS lines say what happened.
    bool threads = false;
#ifdef __ANDROID__
    try {
        const char* value = std::getenv("RETUNED_THREADS");
        std::error_code ignored;
        threads = (value != nullptr && std::string_view(value) == "1") ||
                  (!cacheDirectory.empty() && std::filesystem::exists(cacheDirectory / "retuned_threads.on", ignored));
    } catch (...) {
    }
#else
    (void)cacheDirectory;
#endif
    // The path is the renderer's whatever the switch says: raw_vulkan has no owned draws.
    const char* async = !mRetunedAsync.Enabled ? "off" : mRetunedAsync.RawVulkan ? "on:raw_vulkan" : "on:nri_owned";
    std::fprintf(stderr, "RETUNED_BUILD %s worker_nice=%d checkpoint_s=%lld async=%s family=%s threads=%s\n",
                 Retuned::kBuildLabel, Retuned::kBackgroundWorkerNice,
                 static_cast<long long>(Retuned::CheckpointSchedule::kInterval.count()),
                 async, family, threads ? "on" : "off");
}
