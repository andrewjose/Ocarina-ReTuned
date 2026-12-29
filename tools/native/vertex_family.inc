// ReTuned: the vertex family learned on this device (see retuned_vertex_family.h).
// Every entry point here is best effort: on any failure the renderer behaves
// exactly as it does without a family, completing specialized programs.

// Why the family is not used this launch: logged once, and shown on the start
// menu. The first reason stands.
void GfxRenderingAPIVulkan::RetunedVertexFamilyOff(const char* reason) {
    const char* none = nullptr;
    if (mRetunedVertexFamily.OffReason.compare_exchange_strong(none, reason))
        std::fprintf(stderr, "RETUNED_VERTEX_FAMILY state=off reason=%s\n", reason);
}

Renderer3ds::RetunedShaderNote GfxRenderingAPIVulkan::RetunedShaderPreparationNote() const {
    using Note = Renderer3ds::RetunedShaderNote;
    const auto& family = mRetunedVertexFamily;
    Note note;
    if (const char* reason = family.OffReason.load()) {
        note.Phase = Note::State::Off;
        note.Reason = Retuned::VertexFamilyOffText(reason);
    } else if (family.Preparing.load()) {
        note.Parts = mStartupParts.load();
        note.Prepared = std::min(mStartupPreparedParts.load(), note.Parts);
        note.Failed = family.Failures.load();
        note.Phase = note.Prepared >= note.Parts ? Note::State::Ready : Note::State::Preparing;
    }
    return note;
}

void GfxRenderingAPIVulkan::LoadRetunedVertexFamily() {
    namespace File = Retuned::VertexFamilyFile;
    auto& family = mRetunedVertexFamily;
    std::lock_guard lock(family.Mutex);
    family.Directory.clear();
    family.Contract.clear();
    family.AttemptKey.clear();
    family.Loaded.clear();
    family.Artifacts.clear();
    family.Known.clear();
    family.LoadedCount = 0;
    family.PreparedFragments.clear();
    family.FailedVertices.clear();
    family.PreparationRequested = false;
    family.LearningStopped = false;
    family.OffReason = nullptr;
    family.Preparing = false;
    family.Failures = 0;
    try {
        const char* setting = std::getenv("RETUNED_VERTEX_FAMILY");
        if (setting != nullptr && std::string_view(setting) == "0") return RetunedVertexFamilyOff("env");
        // Always-available programs link pipeline library parts: without
        // them a family has no use, and none is recorded.
        if (!UsesAlwaysAvailablePrograms()) return RetunedVertexFamilyOff("mode");
        if (!mGraphicsPipelineLibrariesEnabled) return RetunedVertexFamilyOff("no_pipeline_libraries");
        auto directory = VulkanShaderCacheDirectory();
        const auto& contract = Renderer::ShadercCompilerContract();
        std::error_code ignored;
        if (directory.empty()) return RetunedVertexFamilyOff("no_cache_dir");
        if (contract.empty()) return RetunedVertexFamilyOff("no_compiler_identity");
        if (std::filesystem::exists(directory / File::kSwitchOffName, ignored)) return RetunedVertexFamilyOff("switch");
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(mPhysicalDevice, &properties);
        char key[96];
        std::snprintf(key, sizeof(key), "%016llx-%08x-%08x-%08x",
                      static_cast<unsigned long long>(File::Hash(contract)), properties.vendorID,
                      properties.deviceID, properties.driverVersion);
        family.Directory = std::move(directory);
        family.Contract = contract;
        family.AttemptKey = key;
        family.Known = File::Load(family.Directory / File::kName, family.Contract);
        family.LoadedCount = family.Known.size();
        const auto attempts = File::ReadAttempts(family.Directory / File::kAttemptsName, family.AttemptKey);
        if (attempts >= File::kMaximumAttempts) {
            // Its preparation kept ending early (closed, killed, out of
            // memory): this compiler and driver go on without it.
            family.LearningStopped = true;
            std::fprintf(stderr, "RETUNED_VERTEX_FAMILY state=disabled reason=preparation_unfinished attempts=%u\n",
                         attempts);
            return RetunedVertexFamilyOff("attempts");
        }
        family.Loaded = family.Known;
        family.Artifacts.reserve(family.Loaded.size());
        for (const auto& program : family.Loaded) family.Artifacts.push_back({program.Source, program.Spirv});
        std::fprintf(stderr, "RETUNED_VERTEX_FAMILY state=loaded programs=%zu attempts=%u\n",
                     family.Loaded.size(), attempts);
    } catch (const std::exception& exception) {
        family.Directory.clear();
        family.Loaded.clear();
        family.Artifacts.clear();
        family.Known.clear();
        family.LoadedCount = 0;
        std::fprintf(stderr, "RETUNED_VERTEX_FAMILY state=failed reason=%s\n", exception.what());
        RetunedVertexFamilyOff("error");
    }
}

// Preparation thread or render thread. Records a vertex program the runtime
// has just compiled from the user's title, for the next launch.
void GfxRenderingAPIVulkan::LearnRetunedVertexProgram(std::string_view source,
                                                      std::span<const uint32_t> spirv) noexcept {
    namespace File = Retuned::VertexFamilyFile;
    auto& family = mRetunedVertexFamily;
    try {
        if (spirv.size() < 5U || spirv.front() != kSpirvMagic || spirv.size() > File::kMaximumWords) return;
        const auto identity = Renderer3ds::IdentifyPicaShaderSource(source);
        if (!identity.Available()) return;
        std::lock_guard lock(family.Mutex);
        if (family.Directory.empty() || family.LearningStopped) return;
        for (const auto& known : family.Known)
            if (known.Source == identity) return;
        if (family.Known.size() >= File::kMaximumPrograms) {
            // Entries of an earlier generator are never requested again: the
            // oldest loaded one makes room. A session never drops its own.
            if (family.LoadedCount == 0U) {
                family.LearningStopped = true;
                return;
            }
            family.Known.erase(family.Known.begin());
            --family.LoadedCount;
        }
        family.Known.push_back({identity, std::vector<uint32_t>(spirv.begin(), spirv.end())});
        std::string error;
        const bool stored = File::Store(family.Directory / File::kName, family.Contract, family.Known, &error);
        std::fprintf(stderr, "RETUNED_VERTEX_FAMILY state=learned programs=%zu stored=%u%s%s\n",
                     family.Known.size(), stored ? 1U : 0U, error.empty() ? "" : " error=", error.c_str());
    } catch (...) {
    }
}

// The startup preparation is about to create the family's parts.
void GfxRenderingAPIVulkan::BeginRetunedVertexFamilyPreparation() {
    namespace File = Retuned::VertexFamilyFile;
    auto& family = mRetunedVertexFamily;
    family.PreparationRequested = true;
    family.Preparing = true;
    const auto path = family.Directory / File::kAttemptsName;
    const auto attempts = File::ReadAttempts(path, family.AttemptKey) + 1U;
    File::WriteAttempts(path, family.AttemptKey, attempts);
    std::fprintf(stderr, "RETUNED_VERTEX_FAMILY state=preparing programs=%zu fragments=%zu attempt=%u\n",
                 family.Artifacts.size(), family.PreparedFragments.size(), attempts);
}

// Runs on the thread that finishes the startup preparation. The count is of
// runs cut short, so one that reached its end clears it: a part this driver
// cannot create would otherwise switch the whole family off after a few
// launches.
std::function<void(size_t)> GfxRenderingAPIVulkan::RetunedVertexFamilyCompletion(bool learned) {
    if (!learned) return [](size_t) {};
    return [family = &mRetunedVertexFamily,
            path = mRetunedVertexFamily.Directory / Retuned::VertexFamilyFile::kAttemptsName](size_t failures) {
        family->Failures = failures;
        std::fprintf(stderr, "RETUNED_VERTEX_FAMILY state=prepared failures=%zu\n", failures);
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
    };
}

// Preparation thread, before the part is counted as prepared. A failed item
// does not say which of its two parts failed: neither is linked by a draw,
// which would create it again and wait for the same failure.
void GfxRenderingAPIVulkan::ExcludeRetunedFailedPart(std::span<const uint32_t> vertex,
                                                     std::span<const uint32_t> fragment) {
    auto& family = mRetunedVertexFamily;
    std::lock_guard lock(family.Mutex);
    family.FailedVertices.insert(vertex.data());
    family.PreparedFragments.erase(fragment.data());
    std::fprintf(stderr, "RETUNED_VERTEX_FAMILY state=part_failed vertex_words=%zu fragment_words=%zu\n",
                 vertex.size(), fragment.size());
}

// A title family's parts are prepared as upstream prepares them. A learned
// family links only what this launch's startup preparation finished, so a draw
// never creates (and waits for) a pipeline library part of its own.
bool GfxRenderingAPIVulkan::RetunedUberPartsPrepared(std::span<const uint32_t> vertex,
                                                     std::span<const uint32_t> fragment) const {
    const auto& family = mRetunedVertexFamily;
    if (!family.Owns(vertex)) return true;
    return family.PreparationRequested && mStartupPreparedParts.load() >= mStartupParts.load() &&
           family.PreparedFragments.contains(fragment.data()) && !family.FailedVertices.contains(vertex.data());
}

bool GfxRenderingAPIVulkan::WantsRetunedVertexPrograms() const {
    auto& family = const_cast<Retuned::VertexFamilyRuntime&>(mRetunedVertexFamily);
    std::lock_guard lock(family.Mutex);
    return !family.Directory.empty() && !family.LearningStopped && !family.PreparationRequested;
}

// Setup thread, before the startup preparation and before any draw: vertex
// sources the host generated from the user's title (retuned_vertex_family_seed.h).
// Compiles the ones not recorded yet and makes the whole family this launch's.
void GfxRenderingAPIVulkan::SeedRetunedVertexPrograms(std::span<const std::string> sources) {
    namespace File = Retuned::VertexFamilyFile;
    auto& family = mRetunedVertexFamily;
    if (!WantsRetunedVertexPrograms() || !mUberNativePicaShaders.empty()) {
        std::fprintf(stderr, "RETUNED_VERTEX_FAMILY state=seed_skipped reason=%s\n",
                     mUberNativePicaShaders.empty() ? "not_wanted" : "programs_resolved");
        return;
    }
    size_t compiled = 0, failed = 0;
    const auto start = std::chrono::steady_clock::now();
    for (const auto& source : sources) {
        if (compiled + failed >= File::kMaximumPrograms) break;
        try {
            const auto identity = Renderer3ds::IdentifyPicaShaderSource(source);
            {
                std::lock_guard lock(family.Mutex);
                bool known = false;
                for (const auto& program : family.Known) known |= program.Source == identity;
                if (known) continue;
            }
            // The persistent SPIR-V cache answers this on every later launch.
            const auto spirv = CompileShaderSpirv(source, true, "retuned_vertex_family.vert");
            LearnRetunedVertexProgram(source, spirv);
            ++compiled;
        } catch (const std::exception& exception) {
            ++failed;
            std::fprintf(stderr, "RETUNED_VERTEX_FAMILY state=seed_compile_failed reason=%s\n", exception.what());
        }
    }
    std::lock_guard lock(family.Mutex);
    // Nothing views Loaded yet: no preparation was requested and no
    // always-available program was resolved.
    family.Loaded = family.Known;
    family.Artifacts.clear();
    family.Artifacts.reserve(family.Loaded.size());
    for (const auto& program : family.Loaded) family.Artifacts.push_back({program.Source, program.Spirv});
    std::fprintf(stderr, "RETUNED_VERTEX_FAMILY state=seeded sources=%zu compiled=%zu failed=%zu programs=%zu ms=%.0f\n",
                 sources.size(), compiled, failed, family.Loaded.size(),
                 std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
}
