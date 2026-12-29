// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// ReTuned test option: start once without the generated shader caches.
//
// An empty file retuned_clear_shader_caches.once in the renderer cache folder
// asks for it. The renderer removes that file first (so a failure cannot
// repeat on every start) and then only the files it is known to generate:
// the files named by the caller and the SPIR-V cache's entries. Nothing else
// in the folder is touched: settings markers, grass data and anything
// unknown stay. No renderer types, so it is unit tested.
#include <cstddef>
#include <filesystem>
#include <span>
#include <string_view>
#include <system_error>

namespace Retuned::ShaderCacheClear {

inline constexpr char kMarkerName[] = "retuned_clear_shader_caches.once";
// Fast::Renderer::SpirvCache keeps every entry (pass variants too) directly in this folder.
inline constexpr char kSpirvDirectory[] = "spirv-v2";

struct Result {
    bool Requested = false;
    size_t Files = 0;
    size_t Failed = 0;
};

// "<hex>_<hex>.spvc", one to sixteen lower-case digits each (SpirvCache::EntryPath).
constexpr bool IsSpirvEntryName(std::string_view name) noexcept {
    constexpr std::string_view suffix = ".spvc";
    if (name.size() <= suffix.size() || name.substr(name.size() - suffix.size()) != suffix) return false;
    name.remove_suffix(suffix.size());
    const size_t separator = name.find('_');
    if (separator == std::string_view::npos) return false;
    for (const auto part : {name.substr(0, separator), name.substr(separator + 1U)}) {
        if (part.empty() || part.size() > 16U) return false;
        for (const char digit : part)
            if (!((digit >= '0' && digit <= '9') || (digit >= 'a' && digit <= 'f'))) return false;
    }
    return true;
}

// "<base>.<digits>.<digits>.tmp": what an interrupted atomic write of base leaves behind.
constexpr bool IsTemporaryOf(std::string_view name, std::string_view base) noexcept {
    constexpr std::string_view suffix = ".tmp";
    if (name.size() <= base.size() + suffix.size() || name.substr(0, base.size()) != base ||
        name.substr(name.size() - suffix.size()) != suffix)
        return false;
    name = name.substr(base.size(), name.size() - base.size() - suffix.size());
    int numbers = 0;
    while (!name.empty()) {
        if (name.front() != '.') return false;
        name.remove_prefix(1U);
        size_t digits = 0;
        while (digits < name.size() && name[digits] >= '0' && name[digits] <= '9') ++digits;
        if (digits == 0U) return false;
        name.remove_prefix(digits);
        ++numbers;
    }
    return numbers == 2;
}

namespace Detail {
// Regular files only, never through a link.
inline void Remove(const std::filesystem::path& file, Result& result) noexcept {
    std::error_code error;
    const auto status = std::filesystem::symlink_status(file, error);
    if (error || !std::filesystem::is_regular_file(status)) return;
    if (std::filesystem::remove(file, error) && !error) ++result.Files;
    else ++result.Failed;
}
} // namespace Detail

// names: the generated files directly in the folder (pipeline caches, the
// vertex family and its counts). Does nothing unless the marker is there.
inline Result ClearIfRequested(const std::filesystem::path& directory,
                               std::span<const std::string_view> names) noexcept {
    Result result;
    try {
        if (directory.empty()) return result;
        std::error_code error;
        const auto marker = directory / kMarkerName;
        if (!std::filesystem::exists(std::filesystem::symlink_status(marker, error)) || error) return result;
        result.Requested = true;
        // First, and whatever it is: asked once, done once.
        if (!std::filesystem::remove(marker, error) || error) {
            ++result.Failed;
            return result;
        }
        for (std::filesystem::directory_iterator entry(directory, error), end; !error && entry != end;
             entry.increment(error)) {
            const auto name = entry->path().filename().string();
            bool known = false;
            for (const auto candidate : names) known |= name == candidate || IsTemporaryOf(name, candidate);
            if (known) Detail::Remove(entry->path(), result);
        }
        const auto spirv = directory / kSpirvDirectory;
        if (std::filesystem::is_directory(std::filesystem::symlink_status(spirv, error)) && !error) {
            for (std::filesystem::directory_iterator entry(spirv, error), end; !error && entry != end;
                 entry.increment(error)) {
                const auto name = entry->path().filename().string();
                bool known = IsSpirvEntryName(name);
                if (!known && name.size() > 4U)
                    if (const auto base = name.find(".spvc."); base != std::string::npos)
                        known = IsSpirvEntryName(std::string_view(name).substr(0, base + 5U)) &&
                                IsTemporaryOf(name, std::string_view(name).substr(0, base + 5U));
                if (known) Detail::Remove(entry->path(), result);
            }
        }
    } catch (...) {
        ++result.Failed;
    }
    return result;
}

} // namespace Retuned::ShaderCacheClear
