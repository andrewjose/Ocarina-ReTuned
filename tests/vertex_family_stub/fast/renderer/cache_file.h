#pragma once
// Test stand-in for the engine's atomic cache writer.
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
namespace Fast::Renderer {
inline bool WriteCacheFileAtomically(const std::filesystem::path& path, std::span<const uint8_t> header,
                                     std::span<const uint8_t> payload, std::string* error) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(header.data()), static_cast<std::streamsize>(header.size()));
    output.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
    if (error) error->clear();
    return static_cast<bool>(output);
}
}
