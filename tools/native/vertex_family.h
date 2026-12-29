// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// ReTuned: the title's vertex-program family, learned on this device.
//
// Upstream embeds the title's vertex programs as precompiled SPIR-V so that a
// draw can link an always-available program instead of waiting for its own.
// ReTuned ships no title-derived shaders, so the family is recorded here the
// first time the runtime compiles each vertex program from the user's own
// title, and offered to the renderer's startup preparation on later launches.
// Nothing in this file is distributed: it lives in the renderer cache folder.
#include "fast/renderer/cache_file.h"
#include "fast/renderer3ds/pica_vertex_artifact.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace Retuned {

struct LearnedVertexProgram {
    Fast::Renderer3ds::PicaShaderSourceIdentity Source;
    std::vector<uint32_t> Spirv;
};

namespace VertexFamilyFile {
inline constexpr uint32_t kMagic = 0x46565452U; // "RTVF"
inline constexpr uint32_t kVersion = 1U;
inline constexpr size_t kMaximumPrograms = 32U;
inline constexpr uint64_t kMaximumWords = 1024U * 1024U; // 4 MiB a program
inline constexpr uint64_t kMaximumBytes = 64ULL * 1024ULL * 1024ULL;
// A preparation that was cut short (app closed or killed) this many times in
// a row is not started again for the same compiler and driver. One that ran
// to its end clears the count, whatever its parts' results.
inline constexpr uint32_t kMaximumAttempts = 5U;
inline constexpr char kName[] = "retuned_vertex_family_v1.bin";
// v2: counts of the first test builds (which also counted failed parts) do not carry over.
inline constexpr char kAttemptsName[] = "retuned_vertex_family_v2.attempts";
// An empty file of this name in the cache folder turns the family off.
inline constexpr char kSwitchOffName[] = "retuned_vertex_family.off";

inline uint64_t Hash(std::span<const uint8_t> bytes, uint64_t seed = 1469598103934665603ULL) {
    for (const auto byte : bytes) seed = (seed ^ byte) * 1099511628211ULL;
    return seed;
}
inline uint64_t Hash(std::string_view text) {
    return Hash({reinterpret_cast<const uint8_t*>(text.data()), text.size()});
}
inline void Append(std::vector<uint8_t>& bytes, uint64_t value, size_t count) {
    for (size_t i = 0; i < count; ++i) bytes.push_back(static_cast<uint8_t>(value >> (8U * i)));
}
inline uint64_t Read(std::span<const uint8_t> bytes, size_t offset, size_t count) {
    uint64_t value = 0;
    for (size_t i = 0; i < count; ++i) value |= uint64_t{bytes[offset + i]} << (8U * i);
    return value;
}

// Layout (little endian): magic u32, version u32, compiler contract hash u64,
// program count u32, zero u32; per program: source id u64, secondary hash u64,
// source size u64, word count u32, zero u32, SPIR-V words; FNV-1a u64 of all
// preceding bytes. Anything unexpected reads as an empty family.
inline std::vector<LearnedVertexProgram> Load(const std::filesystem::path& path, std::string_view contract) {
    std::vector<LearnedVertexProgram> programs;
    try {
        std::error_code error;
        const auto size = std::filesystem::file_size(path, error);
        if (error || size < 32U || size > kMaximumBytes) return {};
        std::ifstream input(path, std::ios::binary);
        std::vector<uint8_t> bytes(static_cast<size_t>(size));
        if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) return {};
        const std::span<const uint8_t> view(bytes);
        const size_t payload = bytes.size() - 8U;
        if (Read(view, 0, 4) != kMagic || Read(view, 4, 4) != kVersion ||
            Read(view, 8, 8) != Hash(contract) || Read(view, payload, 8) != Hash(view.first(payload)))
            return {};
        const auto count = Read(view, 16, 4);
        if (count == 0U || count > kMaximumPrograms) return {};
        size_t offset = 24U;
        for (uint64_t index = 0; index < count; ++index) {
            if (payload - offset < 32U) return {};
            LearnedVertexProgram program;
            program.Source = {Read(view, offset, 8), Read(view, offset + 8U, 8), Read(view, offset + 16U, 8)};
            const auto words = Read(view, offset + 24U, 4);
            offset += 32U;
            if (!program.Source.Available() || words < 5U || words > kMaximumWords ||
                (payload - offset) / 4U < words)
                return {};
            program.Spirv.reserve(static_cast<size_t>(words));
            for (uint64_t word = 0; word < words; ++word, offset += 4U)
                program.Spirv.push_back(static_cast<uint32_t>(Read(view, offset, 4)));
            if (program.Spirv[0] != 0x07230203U) return {};
            programs.push_back(std::move(program));
        }
        if (offset != payload) return {};
    } catch (...) {
        return {};
    }
    return programs;
}

inline bool Store(const std::filesystem::path& path, std::string_view contract,
                  const std::vector<LearnedVertexProgram>& programs, std::string* error) {
    try {
        if (programs.empty() || programs.size() > kMaximumPrograms) return false;
        std::vector<uint8_t> bytes;
        Append(bytes, kMagic, 4); Append(bytes, kVersion, 4); Append(bytes, Hash(contract), 8);
        Append(bytes, programs.size(), 4); Append(bytes, 0, 4);
        for (const auto& program : programs) {
            if (program.Spirv.size() < 5U || program.Spirv.size() > kMaximumWords) return false;
            Append(bytes, program.Source.Id, 8); Append(bytes, program.Source.SecondaryHash, 8);
            Append(bytes, program.Source.Size, 8); Append(bytes, program.Spirv.size(), 4); Append(bytes, 0, 4);
            for (const auto word : program.Spirv) Append(bytes, word, 4);
        }
        std::vector<uint8_t> checksum;
        Append(checksum, Hash(bytes), 8);
        return Fast::Renderer::WriteCacheFileAtomically(path, bytes, checksum, error);
    } catch (const std::exception& exception) {
        if (error) *error = exception.what();
        return false;
    }
}

// "<count> <key>": how many startup preparations of this compiler and driver
// began without finishing. Zero when absent, unreadable or for another key.
inline uint32_t ReadAttempts(const std::filesystem::path& path, std::string_view key) {
    try {
        std::ifstream input(path);
        uint32_t count = 0;
        std::string stored;
        if (!(input >> count >> stored) || stored != key) return 0U;
        return count;
    } catch (...) {
        return 0U;
    }
}
inline void WriteAttempts(const std::filesystem::path& path, std::string_view key, uint32_t count) {
    try {
        std::ofstream output(path, std::ios::trunc);
        output << count << ' ' << key << '\n';
    } catch (...) {
    }
}
} // namespace VertexFamilyFile

// A logged reason, in words for the player.
inline const char* VertexFamilyOffText(std::string_view reason) noexcept {
    if (reason == "switch") return "turned off in settings";
    if (reason == "env") return "turned off by the environment";
    if (reason == "no_pipeline_libraries" || reason == "no_owned_draws") return "not supported by this graphics driver";
    if (reason == "mode" || reason == "no_queue") return "not used by this renderer mode";
    if (reason == "attempts") return "it was interrupted too many times";
    if (reason == "no_programs") return "no shader programs were found";
    if (reason == "no_cache_dir") return "no cache folder";
    if (reason == "no_compiler_identity") return "no shader compiler";
    return "it could not start";
}

// Owned by the Vulkan backend. Loaded is fixed between device initializations:
// Artifacts and every span handed out view it.
struct VertexFamilyRuntime {
    std::filesystem::path Directory;
    std::string Contract;   // shaderc identity: the SPIR-V is its output
    std::string AttemptKey; // contract and driver, without whitespace
    std::vector<LearnedVertexProgram> Loaded;
    std::vector<Fast::Renderer3ds::PicaVertexArtifact> Artifacts;
    // Startup preparation: what it was asked to create from Loaded.
    bool PreparationRequested = false;
    std::unordered_set<const uint32_t*> PreparedFragments;
    // Parts whose creation failed: preparation threads change the two sets
    // under Mutex before they count the part as prepared, and draws read
    // them only once every part is counted.
    std::unordered_set<const uint32_t*> FailedVertices;
    // For the start menu's status line (any thread).
    std::atomic<const char*> OffReason{nullptr};
    std::atomic<bool> Preparing{false};
    std::atomic<size_t> Failures{0};
    // Loaded plus what this session compiled; written by preparation threads.
    std::mutex Mutex;
    std::vector<LearnedVertexProgram> Known;
    size_t LoadedCount = 0; // leading entries of Known that came from the file
    bool LearningStopped = false;

    [[nodiscard]] bool Owns(std::span<const uint32_t> spirv) const noexcept {
        for (const auto& artifact : Artifacts)
            if (artifact.Spirv.data() == spirv.data()) return true;
        return false;
    }
};

} // namespace Retuned
