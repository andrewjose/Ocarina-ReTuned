// ReTuned: persist the Vulkan and NRI pipeline caches while the game runs.
// Upstream writes them only in Shutdown(). A mobile process is usually swiped
// away or reclaimed in the background instead, so nothing the driver compiled
// in that session reached the disk and every pipeline was compiled again.
// When: retuned_pipeline_cache_schedule.h.

void GfxRenderingAPIVulkan::JoinPipelineCacheCheckpoint() {
    if (mPipelineCacheCheckpointThread.joinable()) mPipelineCacheCheckpointThread.join();
}

// Any thread. Reads both caches (Vulkan pipeline caches are internally
// synchronized) and replaces the two files atomically. Never throws.
void GfxRenderingAPIVulkan::WritePipelineCacheCheckpoint(
    const std::filesystem::path& path, const std::filesystem::path& nriPath) {
    try {
        const auto start = std::chrono::steady_clock::now();
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(mPhysicalDevice, &properties);
        const auto header = MakePipelineCacheHeader(properties);
        std::string error;
        size_t nriBytes = 0, vulkanBytes = 0;
        const auto nriData = mNriPicaPipelineBridge.GetPipelineCacheData();
        if (!nriPath.empty() && !nriData.empty() && nriData.size() <= kMaximumNriPipelineCacheBytes &&
            StorePipelineCacheData(nriPath, header, nriData, &error, kMaximumNriPipelineCacheBytes))
            nriBytes = nriData.size();
        size_t size = 0;
        if (!path.empty() && mPipelineCache != VK_NULL_HANDLE &&
            vkGetPipelineCacheData(mDevice, mPipelineCache, &size, nullptr) == VK_SUCCESS &&
            size != 0 && size <= kMaximumPipelineCacheBytes) {
            std::vector<uint8_t> data(size);
            // VK_INCOMPLETE (the cache grew meanwhile) is left for the next checkpoint.
            if (vkGetPipelineCacheData(mDevice, mPipelineCache, &size, data.data()) == VK_SUCCESS &&
                size != 0 && size <= data.size()) {
                data.resize(size);
                if (StorePipelineCacheData(path, header, data, &error)) vulkanBytes = data.size();
            }
        }
        std::fprintf(stderr, "RETUNED_PIPELINE_CACHE_CHECKPOINT nri_bytes=%zu vulkan_bytes=%zu ms=%.0f%s%s\n",
                     nriBytes, vulkanBytes,
                     std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(),
                     error.empty() ? "" : " error=", error.c_str());
    } catch (const std::exception& exception) {
        std::fprintf(stderr, "RETUNED_PIPELINE_CACHE_CHECKPOINT failed=%s\n", exception.what());
    } catch (...) {
        std::fprintf(stderr, "RETUNED_PIPELINE_CACHE_CHECKPOINT failed=unknown\n");
    }
}

// Render thread (or a synchronous render-stream command). Periodic calls hand
// the write to a short-lived thread; force writes inline, for the moment the
// app is sent to the background.
void GfxRenderingAPIVulkan::CheckpointPipelineCaches(bool force) {
    // Forced when the app goes to the background: the pause is not a frame.
    if (force) mRetunedFrameStats.Window.Suspend();
    if (mDevice == VK_NULL_HANDLE) return;
    const auto now = std::chrono::steady_clock::now();
    auto& schedule = mPipelineCacheCheckpointSchedule;
    schedule.Observe(now, mNativePicaVulkanPipelineCreations +
                              mNriPicaPipelineBridge.PipelineStatistics().CreationAttempts);
    if (!schedule.Dirty()) return;
    if (!force && (mPipelineCacheCheckpointBusy.load(std::memory_order_acquire) || !schedule.Due(now))) return;
    // Everything observed so far is this write's; what follows waits for the next.
    schedule.Written(now);
    {
        // The shutdown report of these counters is rarely reached on a phone.
        const auto& counters = mNativePicaPreparationCounters;
        const auto count = [](uint64_t value) { return static_cast<unsigned long long>(value); };
        std::fprintf(stderr,
                     "RETUNED_PREPARATION_STATS specialized_draws=%llu uber_draws=%llu completed_draws=%llu "
                     "complete_ms=%.1f max_complete_ms=%.1f uber_unavailable=%llu/%llu/%llu/%llu/%llu/%llu\n",
                     count(counters.SpecializedDraws), count(counters.UberDraws), count(counters.CompletedDraws),
                     counters.CompleteMilliseconds, counters.MaximumCompleteMilliseconds,
                     count(counters.UberUnavailable[0]), count(counters.UberUnavailable[1]),
                     count(counters.UberUnavailable[2]), count(counters.UberUnavailable[3]),
                     count(counters.UberUnavailable[4]), count(counters.UberUnavailable[5]));
    }
    const auto path = VulkanPipelineCachePath();
    const auto nriPath = VulkanPipelineCachePath(true);
    if (path.empty()) return;
    JoinPipelineCacheCheckpoint();
    if (force) {
        WritePipelineCacheCheckpoint(path, nriPath);
        return;
    }
    mPipelineCacheCheckpointBusy.store(true, std::memory_order_release);
    try {
        mPipelineCacheCheckpointThread = std::thread([this, path, nriPath] {
            // Below the game, audio and render threads, like the preparation threads.
            Renderer3ds::LowerPicaPreparationThreadPriority();
            WritePipelineCacheCheckpoint(path, nriPath);
            mPipelineCacheCheckpointBusy.store(false, std::memory_order_release);
        });
    } catch (...) {
        mPipelineCacheCheckpointBusy.store(false, std::memory_order_release);
    }
}
