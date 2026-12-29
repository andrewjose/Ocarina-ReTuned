// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Test options kept as empty marker files in the renderer cache folder, where
// the renderer reads them when it starts. A switch is one table row: add a
// row to add a checkbox.
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace RetunedFrontend {

struct TestSwitch {
    const char* Label;
    const char* Marker;  // file name in the renderer cache folder
    bool MarkerMeansOn;  // false: the file turns the option off
    // A file the renderer keeps about this option, removed whenever the
    // switch is set so the option starts afresh (null: none).
    const char* ResetOnChange = nullptr;
};

inline constexpr TestSwitch TestSwitches[] = {
    {"Show objects as soon as their shaders are ready (no freezes)", "retuned_async_shaders.off", false},
    // Its count of unfinished preparations: switching the option back and
    // forth between restarts must not add up to the limit that turns it off.
    {"Prepare shaders on first launch", "retuned_vertex_family.off", false, "retuned_vertex_family_v2.attempts"},
    {"Keep the game on the fast CPU cores", "retuned_threads.on", true},
    // One shot: the renderer removes the file when it starts, then the caches.
    {"Clear shader caches at next start", "retuned_clear_shader_caches.once", true},
};

// The folder the host gave the renderer; empty when it did not name one.
inline std::filesystem::path TestSwitchDirectory() {
#ifdef _WIN32
    const wchar_t* value = _wgetenv(L"TRIAEVUM_RENDERER_CACHE_DIR");
#else
    const char* value = std::getenv("TRIAEVUM_RENDERER_CACHE_DIR");
#endif
    return value != nullptr && *value != 0 ? std::filesystem::path(value) : std::filesystem::path();
}

inline bool TestSwitchOn(const std::filesystem::path& directory, const TestSwitch& option) noexcept {
    std::error_code error;
    return std::filesystem::exists(directory / option.Marker, error) == option.MarkerMeansOn;
}

// Creates or removes the marker. False if the folder could not be changed.
inline bool SetTestSwitch(const std::filesystem::path& directory, const TestSwitch& option, bool on) noexcept {
    try {
        std::error_code error;
        const auto marker = directory / option.Marker;
        if (option.ResetOnChange != nullptr) std::filesystem::remove(directory / option.ResetOnChange, error);
        if (on == option.MarkerMeansOn) {
            std::filesystem::create_directories(directory, error);
            std::ofstream(marker, std::ios::app).flush();
        } else {
            std::filesystem::remove(marker, error);
        }
        return TestSwitchOn(directory, option) == on;
    } catch (...) {
        return false;
    }
}

} // namespace RetunedFrontend
