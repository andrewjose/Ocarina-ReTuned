#include "../tools/native/vertex_family.h"
#include <cassert>
#include <filesystem>
#include <fstream>

int main(int argc, char** argv) {
    assert(argc == 2);
    namespace File = Retuned::VertexFamilyFile;
    const std::filesystem::path directory = argv[1];
    const auto path = directory / File::kName;
    std::vector<Retuned::LearnedVertexProgram> programs(2);
    programs[0].Source = {1, 2, 3};
    programs[0].Spirv = {0x07230203U, 0x10000U, 7U, 9U, 0U, 0x20011U, 1U};
    programs[1].Source = {4, 5, 6};
    programs[1].Spirv = {0x07230203U, 0x10000U, 7U, 9U, 0U};
    std::string error;
    assert(File::Store(path, "compiler-a", programs, &error));
    const auto loaded = File::Load(path, "compiler-a");
    assert(loaded.size() == 2 && loaded[0].Spirv == programs[0].Spirv && loaded[1].Source == programs[1].Source);
    // Another compiler, a damaged file and a short file all read as no family.
    assert(File::Load(path, "compiler-b").empty());
    {
        std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
        file.seekp(40);
        file.put('\x55');
    }
    assert(File::Load(path, "compiler-a").empty());
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file << "short";
    }
    assert(File::Load(path, "compiler-a").empty());
    assert(File::Load(directory / "missing.bin", "compiler-a").empty());
    assert(!File::Store(path, "compiler-a", {}, &error));
    programs[0].Spirv.resize(4);
    assert(!File::Store(path, "compiler-a", programs, &error));

    const auto attempts = directory / File::kAttemptsName;
    assert(File::ReadAttempts(attempts, "key") == 0U);
    File::WriteAttempts(attempts, "key", 2U);
    assert(File::ReadAttempts(attempts, "key") == 2U && File::ReadAttempts(attempts, "other") == 0U);
    // Counts written by the first test builds, under the old name, are not read.
    assert(std::string_view(File::kAttemptsName) != "retuned_vertex_family.attempts" && File::kMaximumAttempts == 5U);
    for (const char* reason : {"switch", "env", "mode", "no_pipeline_libraries", "attempts", "no_programs", "other"})
        assert(Retuned::VertexFamilyOffText(reason)[0] != 0);
    assert(std::string_view(Retuned::VertexFamilyOffText("switch")) == "turned off in settings");

    Retuned::VertexFamilyRuntime runtime;
    runtime.Loaded = loaded;
    for (const auto& program : runtime.Loaded) runtime.Artifacts.push_back({program.Source, program.Spirv});
    assert(runtime.Owns(runtime.Loaded[1].Spirv) && !runtime.Owns(programs[1].Spirv));
    return 0;
}
