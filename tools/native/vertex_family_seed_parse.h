// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// ReTuned: locate the title's vertex shader binaries in the user's own RomFS
// image and decode their program tables. Nothing read here is stored outside
// the device's renderer cache. The DVLB/DVLE decoding follows TriAevum's
// developer tool tools/renderer/tev_program/build_vertex_artifacts.cpp.
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace Retuned::VertexSeed {

using Bytes = std::vector<uint8_t>;

inline constexpr size_t kMaximumShaderBinaries = 8U;
inline constexpr uint64_t kMaximumShaderBinaryBytes = 1024U * 1024U;
inline constexpr size_t kMaximumProgramWords = 4096U;
inline constexpr size_t kMaximumEntries = 16U;

inline uint32_t Word(const Bytes& bytes, size_t at) {
    if (at > bytes.size() || bytes.size() - at < 4U) throw std::runtime_error("truncated data");
    return uint32_t(bytes[at]) | uint32_t(bytes[at + 1U]) << 8U | uint32_t(bytes[at + 2U]) << 16U |
           uint32_t(bytes[at + 3U]) << 24U;
}
inline uint64_t Word64(const Bytes& bytes, size_t at) {
    return Word(bytes, at) | uint64_t(Word(bytes, at + 4U)) << 32U;
}

// Every "*.shbin" file of a Level-3 RomFS image (optionally inside an IVFC
// container), in file-table order. Bounded: metadata tables up to 16 MiB,
// at most kMaximumShaderBinaries files of kMaximumShaderBinaryBytes each.
inline std::vector<Bytes> ReadShaderBinaries(const std::filesystem::path& path, uint64_t offset, uint64_t size) {
    const uint64_t fileSize = std::filesystem::file_size(path);
    if (offset > fileSize) throw std::runtime_error("RomFS offset outside file");
    if (size == 0U) size = fileSize - offset;
    if (size > fileSize - offset) throw std::runtime_error("RomFS size outside file");
    std::ifstream stream(path, std::ios::binary);
    const auto read = [&](uint64_t at, uint64_t count) {
        if (at > size || count > size - at || count > 16U * 1024U * 1024U)
            throw std::runtime_error("RomFS read outside image");
        Bytes result(static_cast<size_t>(count));
        stream.seekg(static_cast<std::streamoff>(offset + at));
        if (count != 0U && !stream.read(reinterpret_cast<char*>(result.data()), static_cast<std::streamsize>(count)))
            throw std::runtime_error("cannot read RomFS");
        return result;
    };
    const uint64_t base = Word(read(0, 4), 0) == 0x43465649U ? 0x1000U : 0U;
    const auto header = read(base, 40);
    if (Word(header, 0) != 40U) throw std::runtime_error("not a Level-3 RomFS");
    const auto files = read(base + Word(header, 28), Word(header, 32));
    const uint64_t data = base + Word(header, 36);
    constexpr char kSuffix[] = ".shbin";
    constexpr size_t kSuffixLength = sizeof(kSuffix) - 1U;
    std::vector<Bytes> result;
    for (size_t record = 0; record < files.size();) {
        const size_t nameBytes = Word(files, record + 28U);
        if (nameBytes % 2U != 0U || nameBytes > files.size() - record - 32U)
            throw std::runtime_error("invalid RomFS file name");
        bool match = nameBytes >= kSuffixLength * 2U;
        for (size_t i = 0; match && i < kSuffixLength; ++i) {
            const size_t at = record + 32U + nameBytes - (kSuffixLength - i) * 2U;
            match = files[at] == static_cast<uint8_t>(kSuffix[i]) && files[at + 1U] == 0U;
        }
        const uint64_t payload = Word64(files, record + 8U), length = Word64(files, record + 16U);
        if (match && length != 0U && length <= kMaximumShaderBinaryBytes && result.size() < kMaximumShaderBinaries) {
            if (data > size || payload > size - data || length > size - data - payload)
                throw std::runtime_error("RomFS payload outside image");
            result.push_back(read(data + payload, length));
        }
        record += (32U + nameBytes + 3U) & ~size_t(3);
    }
    return result;
}

// One vertex entry point of a shader binary, as the PICA registers a draw of
// it carries: program and swizzle words, main offset, output mask and the
// packed output semantic maps (registers 0x50.., count in 0x4F).
struct VertexEntry {
    std::vector<uint32_t> Program;
    std::vector<uint32_t> Swizzles;
    uint32_t MainOffset = 0;
    uint32_t OutputMask = 0;
    std::array<uint32_t, 7> OutputMaps{};
    uint32_t OutputMapCount = 0;
};

// Throws on anything that is not a well-formed vertex DVLB; geometry entries
// are skipped. The caller treats a throw as "no programs from this file".
inline std::vector<VertexEntry> DecodeShaderBinary(const Bytes& bytes) {
    if (Word(bytes, 0) != 0x424c5644U) throw std::runtime_error("not DVLB");
    const size_t count = Word(bytes, 4);
    if (count == 0U || count > kMaximumEntries || count > (bytes.size() - 8U) / 4U)
        throw std::runtime_error("invalid DVLE table");
    const size_t dvlp = 8U + count * 4U;
    if (Word(bytes, dvlp) != 0x504c5644U) throw std::runtime_error("not DVLP");
    const size_t programWords = Word(bytes, dvlp + 12U), swizzleWords = Word(bytes, dvlp + 20U);
    if (programWords == 0U || programWords > kMaximumProgramWords || swizzleWords > kMaximumProgramWords)
        throw std::runtime_error("invalid program size");
    VertexEntry shared;
    const size_t programAt = dvlp + Word(bytes, dvlp + 8U), swizzleAt = dvlp + Word(bytes, dvlp + 16U);
    for (size_t i = 0; i < programWords; ++i) shared.Program.push_back(Word(bytes, programAt + 4U * i));
    // Operand descriptors are eight bytes each; the pattern is the first word.
    for (size_t i = 0; i < swizzleWords; ++i) shared.Swizzles.push_back(Word(bytes, swizzleAt + 8U * i));
    std::vector<VertexEntry> entries;
    for (size_t entry = 0; entry < count; ++entry) {
        const size_t dvle = Word(bytes, 8U + 4U * entry);
        if (Word(bytes, dvle) != 0x454c5644U) throw std::runtime_error("not DVLE");
        if (((Word(bytes, dvle + 4U) >> 16U) & 255U) != 0U) continue; // geometry shader entry
        VertexEntry result = shared;
        result.MainOffset = Word(bytes, dvle + 8U);
        if (result.MainOffset >= programWords) throw std::runtime_error("invalid entry point");
        std::array<uint32_t, 16> maps;
        maps.fill(0x1f1f1f1fU);
        const size_t table = dvle + Word(bytes, dvle + 40U), outputs = Word(bytes, dvle + 44U);
        if (outputs > bytes.size() / 8U) throw std::runtime_error("invalid output table");
        for (size_t i = 0; i < outputs; ++i) {
            const uint32_t descriptor = Word(bytes, table + 8U * i);
            const unsigned kind = descriptor & 0xffffU, reg = descriptor >> 16U;
            const uint32_t mask = Word(bytes, table + 8U * i + 4U);
            if (reg >= 16U || mask == 0U || (mask & ~15U) != 0U) throw std::runtime_error("invalid output register");
            // Native output semantic bases (position, quaternion, color, UV0,
            // UV0.w, UV1, UV2, reserved, view) and their widths.
            constexpr unsigned bases[]{0, 4, 8, 12, 16, 14, 22, 31, 18};
            constexpr unsigned lengths[]{4, 4, 4, 2, 1, 2, 2, 0, 4};
            if (kind >= std::size(bases) || lengths[kind] == 0U) throw std::runtime_error("unsupported output semantic");
            unsigned component = 0;
            for (unsigned lane = 0; lane < 4U; ++lane) {
                if ((mask & (1U << lane)) == 0U) continue;
                if (component >= lengths[kind]) throw std::runtime_error("output semantic too wide");
                const unsigned shift = lane * 8U;
                if (((maps[reg] >> shift) & 31U) != 31U) throw std::runtime_error("overlapping output semantics");
                maps[reg] = (maps[reg] & ~(255U << shift)) | ((bases[kind] + component++) << shift);
            }
            result.OutputMask |= 1U << reg;
        }
        for (size_t reg = 0; reg < maps.size(); ++reg) {
            if ((result.OutputMask & (1U << reg)) == 0U) continue;
            if (result.OutputMapCount >= result.OutputMaps.size()) throw std::runtime_error("too many outputs");
            result.OutputMaps[result.OutputMapCount++] = maps[reg];
        }
        entries.push_back(std::move(result));
    }
    return entries;
}

} // namespace Retuned::VertexSeed
