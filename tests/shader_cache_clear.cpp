#include "../tools/native/shader_cache_clear.h"
#include <array>
#include <cassert>
#include <fstream>
#include <string>
#include <vector>

using namespace Retuned::ShaderCacheClear;
namespace fs = std::filesystem;

static_assert(IsSpirvEntryName("0_0.spvc") && IsSpirvEntryName("cbf29ce484222325_1a2b3c.spvc"));
static_assert(!IsSpirvEntryName(".spvc") && !IsSpirvEntryName("_.spvc") && !IsSpirvEntryName("12_.spvc"));
static_assert(!IsSpirvEntryName("AB_12.spvc") && !IsSpirvEntryName("12_34.spv") && !IsSpirvEntryName("12_34_56.spvc"));
static_assert(!IsSpirvEntryName("12345678901234567_1.spvc") && !IsSpirvEntryName("../1_2.spvc"));
static_assert(IsTemporaryOf("pipeline_cache.bin.12.345.tmp", "pipeline_cache.bin"));
static_assert(!IsTemporaryOf("pipeline_cache.bin.tmp", "pipeline_cache.bin"));
static_assert(!IsTemporaryOf("pipeline_cache.bin.1.2.3.tmp", "pipeline_cache.bin"));
static_assert(!IsTemporaryOf("pipeline_cache.bin.1.x.tmp", "pipeline_cache.bin"));
static_assert(!IsTemporaryOf("pipeline_cache.binx.1.2.tmp", "pipeline_cache.bin"));
static_assert(!IsTemporaryOf("pipeline_cache.bin", "pipeline_cache.bin"));

static void Touch(const fs::path& path) {
    fs::create_directories(path.parent_path());
    std::ofstream(path) << "x";
    assert(fs::exists(path));
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const fs::path directory = fs::path(argv[1]) / "cache", outside = fs::path(argv[1]) / "outside.bin";
    constexpr std::array<std::string_view, 5> names{
        "pipeline_cache.bin", "nri_pipeline_cache.bin", "retuned_vertex_family_v1.bin",
        "retuned_vertex_family_v2.attempts", "retuned_vertex_family.attempts"};
    const std::vector<std::string> removed{
        "pipeline_cache.bin", "nri_pipeline_cache.bin", "nri_pipeline_cache.bin.7.9.tmp",
        "retuned_vertex_family_v1.bin", "retuned_vertex_family_v2.attempts", "retuned_vertex_family.attempts",
        "spirv-v2/cbf29ce484222325_84222325cbf29ce4.spvc", "spirv-v2/1_2.spvc", "spirv-v2/1_2.spvc.44.55.tmp"};
    const std::vector<std::string> kept{
        "retuned_async_shaders.off", "retuned_vertex_family.off", "retuned_threads.on", "retuned_title_o2.on",
        "grass_texture_signatures.bin", "grass_placements_v1/area.bin", "dlss_feature.txt", "unknown.bin",
        "pipeline_cache.bin.bak", "pipeline_cache.bin.tmp", "retuned_vertex_family_v3.bin",
        "spirv-v2/notes.txt", "spirv-v2/1_2.spv", "spirv-v2/X_2.spvc", "spirv-v2/nested/1_2.spvc",
        "spirv-v3/1_2.spvc", "other/pipeline_cache.bin", "1_2.spvc"};
    const auto fill = [&] {
        for (const auto& name : removed) Touch(directory / name);
        for (const auto& name : kept) Touch(directory / name);
        Touch(outside);
        // A directory with a cache's name, and a link with one: neither is a generated file.
        fs::create_directories(directory / "spirv-v2" / "3_4.spvc");
        std::error_code ignored;
        fs::remove(directory / "spirv-v2" / "5_6.spvc", ignored);
        fs::create_symlink(outside, directory / "spirv-v2" / "5_6.spvc");
    };
    const auto survivors = [&] {
        for (const auto& name : kept) assert(fs::exists(directory / name));
        assert(fs::is_directory(directory / "spirv-v2" / "3_4.spvc"));
        assert(fs::is_symlink(directory / "spirv-v2" / "5_6.spvc") && fs::exists(outside));
    };

    // No folder, an empty path, no marker: nothing happens.
    assert(!ClearIfRequested({}, names).Requested);
    assert(!ClearIfRequested(directory, names).Requested);
    fill();
    auto result = ClearIfRequested(directory, names);
    assert(!result.Requested && result.Files == 0U && result.Failed == 0U);
    for (const auto& name : removed) assert(fs::exists(directory / name));

    // With the marker: it goes, and exactly the generated files with it.
    Touch(directory / kMarkerName);
    result = ClearIfRequested(directory, names);
    assert(result.Requested && result.Files == removed.size() && result.Failed == 0U);
    assert(!fs::exists(directory / kMarkerName));
    for (const auto& name : removed) assert(!fs::exists(directory / name));
    survivors();
    assert(fs::is_directory(directory / "spirv-v2"));

    // One shot: the next start clears nothing.
    fill();
    result = ClearIfRequested(directory, names);
    assert(!result.Requested);
    for (const auto& name : removed) assert(fs::exists(directory / name));

    // Without a SPIR-V folder, and with a link in its place.
    fs::remove_all(directory / "spirv-v2");
    Touch(directory / kMarkerName);
    result = ClearIfRequested(directory, names);
    assert(result.Requested && result.Files == 6U && result.Failed == 0U);
    Touch(fs::path(argv[1]) / "elsewhere" / "1_2.spvc");
    fs::create_directory_symlink(fs::path(argv[1]) / "elsewhere", directory / "spirv-v2");
    Touch(directory / kMarkerName);
    result = ClearIfRequested(directory, names);
    assert(result.Requested && result.Files == 0U && fs::exists(fs::path(argv[1]) / "elsewhere" / "1_2.spvc"));
    for (const auto& name : kept)
        if (name.rfind("spirv-v2/", 0) != 0) assert(fs::exists(directory / name));

    // A marker that cannot be removed (a non-empty folder of that name) clears nothing.
    Touch(directory / kMarkerName / "inside");
    Touch(directory / "pipeline_cache.bin");
    result = ClearIfRequested(directory, names);
    assert(result.Requested && result.Files == 0U && result.Failed == 1U && fs::exists(directory / "pipeline_cache.bin"));
    return 0;
}
