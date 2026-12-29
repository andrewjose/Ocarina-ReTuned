// Synthetic RomFS image and synthetic three-instruction shader binary: no
// title data. Covers the RomFS walk and the DVLB/DVLE decoding.
#include "../tools/native/vertex_family_seed_parse.h"
#include <cassert>
#include <string>
using Bytes = std::vector<uint8_t>;
static void Put(Bytes& b, size_t at, uint32_t v) { if (b.size() < at + 4) b.resize(at + 4); for (int i = 0; i < 4; ++i) b[at + i] = uint8_t(v >> (8 * i)); }
static Bytes Shbin() {
    Bytes b;
    Put(b, 0, 0x424c5644); Put(b, 4, 1); Put(b, 8, 12 + 40);            // DVLB, one DVLE after the DVLP header
    const size_t p = 12;
    Put(b, p, 0x504c5644); Put(b, p + 8, 40 + 64); Put(b, p + 12, 3);    // program at dvlp+104, 3 words
    Put(b, p + 16, 40 + 64 + 12); Put(b, p + 20, 1);                     // one operand descriptor
    const size_t d = 12 + 40;
    Put(b, d, 0x454c5644); Put(b, d + 4, 0); Put(b, d + 8, 0); Put(b, d + 12, 3);
    Put(b, d + 40, 48); Put(b, d + 44, 2);                               // output table at dvle+48, two outputs
    Put(b, d + 48, 0 | (0u << 16)); Put(b, d + 52, 0xF);                 // o0 = position.xyzw
    Put(b, d + 56, 2 | (1u << 16)); Put(b, d + 60, 0xF);                 // o1 = color.rgba
    const size_t code = p + 104;
    Put(b, code, 0x4C000000); Put(b, code + 4, 0x4C201000); Put(b, code + 8, 0x88000000); // mov o0,v0; mov o1,v1; end
    Put(b, code + 12, 0xF | (0x1Bu << 5) | (0x1Bu << 14) | (0x1Bu << 23)); Put(b, code + 16, 0);
    return b;
}
static void Name(Bytes& t, size_t at, const std::string& s) { for (size_t i = 0; i < s.size(); ++i) { if (t.size() < at + 2 * i + 2) t.resize(at + 2 * i + 2); t[at + 2 * i] = uint8_t(s[i]); } }
int main(int argc, char** argv) {
    assert(argc == 2);
    const std::filesystem::path dir = argv[1];
    const Bytes shbin = Shbin();
    // Level-3 RomFS: header(40), dir table (root), file table (two files), data.
    Bytes dirs(24, 0), files;
    auto addFile = [&](const std::string& name, uint64_t off, uint64_t len) {
        const size_t r = files.size(); files.resize(r + 32);
        Put(files, r, 0); Put(files, r + 8, uint32_t(off)); Put(files, r + 16, uint32_t(len)); Put(files, r + 28, uint32_t(name.size() * 2));
        Name(files, r + 32, name); files.resize((files.size() + 3) & ~size_t(3));
    };
    addFile("readme.txt", 0, 16); addFile("Synthetic.shbin", 16, shbin.size());
    Bytes image(40, 0);
    Put(image, 0, 40); Put(image, 12, 40); Put(image, 16, uint32_t(dirs.size()));
    Put(image, 28, uint32_t(40 + dirs.size())); Put(image, 32, uint32_t(files.size()));
    const uint32_t data = uint32_t((40 + dirs.size() + files.size() + 15) & ~size_t(15)); Put(image, 36, data);
    image.insert(image.end(), dirs.begin(), dirs.end()); image.insert(image.end(), files.begin(), files.end());
    image.resize(data + 16, 0x41); image.insert(image.end(), shbin.begin(), shbin.end());
    const auto romfs = dir / "romfs.bin";
    { std::ofstream o(romfs, std::ios::binary); o.write((const char*)image.data(), image.size()); }

    const auto binaries = Retuned::VertexSeed::ReadShaderBinaries(romfs, 0, 0);
    assert(binaries.size() == 1 && binaries[0] == shbin);
    const auto entries = Retuned::VertexSeed::DecodeShaderBinary(binaries[0]);
    assert(entries.size() == 1 && entries[0].Program.size() == 3 && entries[0].OutputMask == 3 && entries[0].OutputMapCount == 2);
    assert(entries[0].OutputMaps[0] == 0x03020100U && entries[0].OutputMaps[1] == 0x0b0a0908U);
    // Truncated and foreign inputs are rejected, not crashed on.
    Bytes cut(shbin.begin(), shbin.begin() + 60);
    bool threw = false;
    try {
        Retuned::VertexSeed::DecodeShaderBinary(cut);
    } catch (const std::exception&) {
        threw = true;
    }
    assert(threw);
    threw = false;
    try {
        Retuned::VertexSeed::DecodeShaderBinary(Bytes(64, 0));
    } catch (const std::exception&) {
        threw = true;
    }
    assert(threw);
    return 0;
}
