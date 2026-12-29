#pragma once
// Test stand-in for the engine's vertex artifact types.
#include <cstdint>
#include <span>
namespace Fast::Renderer3ds {
struct PicaShaderSourceIdentity {
    uint64_t Id = 0, SecondaryHash = 0, Size = 0;
    [[nodiscard]] bool Available() const noexcept { return Id != 0U && SecondaryHash != 0U && Size != 0U; }
    bool operator==(const PicaShaderSourceIdentity&) const = default;
};
struct PicaVertexArtifact {
    PicaShaderSourceIdentity Source;
    std::span<const uint32_t> Spirv;
};
}
