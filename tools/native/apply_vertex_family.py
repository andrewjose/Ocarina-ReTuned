"""Learn the title's vertex programs on the device so draws can link always-available programs."""
from pathlib import Path


def apply(root):
    base = Path(root) / 'runtime/three_ds_recomp'
    assets = Path(__file__).parent

    def edit(name, before, after):
        path = base / name
        source = path.read_text()
        if after in source:
            return
        if source.count(before) != 1:
            raise ValueError('Vertex family context changed: ' + name)
        path.write_text(source.replace(before, after))

    (base / 'include/fast/renderer3ds/retuned_vertex_family.h').write_text((assets / 'vertex_family.h').read_text())
    header = 'include/fast/backends/gfx_vulkan.h'
    edit(header, '#include <mutex>', '#include <mutex>\n#include "fast/renderer3ds/retuned_vertex_family.h"')
    edit(header, '    void PrepareNativePicaProgram(NativePicaProgramPreparation& preparation);',
         '    void PrepareNativePicaProgram(NativePicaProgramPreparation& preparation);\n'
         '    void LoadRetunedVertexFamily();\n'
         '    [[nodiscard]] bool WantsRetunedVertexPrograms() const override;\n'
         '    [[nodiscard]] Renderer3ds::RetunedShaderNote RetunedShaderPreparationNote() const override;\n'
         '    void SeedRetunedVertexPrograms(std::span<const std::string> sources) override;\n'
         '    void LearnRetunedVertexProgram(std::string_view source, std::span<const uint32_t> spirv) noexcept;\n'
         '    void BeginRetunedVertexFamilyPreparation();\n'
         '    std::function<void(size_t)> RetunedVertexFamilyCompletion(bool learned);\n'
         '    void RetunedVertexFamilyOff(const char* reason);\n'
         '    void ExcludeRetunedFailedPart(std::span<const uint32_t> vertex, std::span<const uint32_t> fragment);\n'
         '    bool RetunedUberPartsPrepared(std::span<const uint32_t> vertex,\n'
         '                                  std::span<const uint32_t> fragment) const;')
    edit(header, '    std::atomic<size_t> mStartupParts{0};',
         '    std::atomic<size_t> mStartupParts{0};\n    Retuned::VertexFamilyRuntime mRetunedVertexFamily;')
    source = 'src/fast/backends/'
    (base / source / 'retuned_vertex_family.inc').write_text((assets / 'vertex_family.inc').read_text())
    shaders = source + 'gfx_vulkan_shaders.cpp'
    edit(shaders, 'VkShaderModule GfxRenderingAPIVulkan::CreateShaderModuleFromSpirv(',
         '#include "retuned_vertex_family.inc"\n\n'
         'VkShaderModule GfxRenderingAPIVulkan::CreateShaderModuleFromSpirv(')
    # The device, its library policy and the cache directory are known here.
    edit(source + 'gfx_vulkan_lifecycle.cpp', '    CreatePipelineCache();',
         '    CreatePipelineCache();\n    LoadRetunedVertexFamily();')
    # Record each vertex program the runtime compiles from the user's title.
    edit(source + 'gfx_vulkan_pica_pipelines.cpp', '    if (!preparation.Nri) return;',
         '    if (preparation.ResolveVertex)\n'
         '        LearnRetunedVertexProgram(preparation.VertexSource, preparation.VertexSpirv);\n'
         '    if (!preparation.Nri) return;')
    # An always-available program may take its vertex module from the learned family.
    edit(shaders,
         '        const auto vertex = Renderer3ds::FindPicaVertexArtifact(draw.VertexArtifacts, variant.VertexShaderSource);',
         '        auto vertex = Renderer3ds::FindPicaVertexArtifact(draw.VertexArtifacts, variant.VertexShaderSource);\n'
         '        if (vertex.Spirv.empty())\n'
         '            vertex = Renderer3ds::FindPicaVertexArtifact(mRetunedVertexFamily.Artifacts,\n'
         '                                                         variant.VertexShaderSource);')
    edit(shaders,
         '        else if (fragment.empty()) unavailable = NativePicaUberUnavailable::FragmentNotBuiltIn;',
         '        else if (fragment.empty()) unavailable = NativePicaUberUnavailable::FragmentNotBuiltIn;\n'
         '        else if (!RetunedUberPartsPrepared(vertex.Spirv, fragment))\n'
         '            unavailable = NativePicaUberUnavailable::VertexNotBuiltIn;')
    # Startup preparation: the learned family stands in for a missing title family.
    vulkan = source + 'gfx_vulkan.cpp'
    edit(vulkan,
         '    std::vector<Item> items = Renderer3ds::PicaStartupProgramParts(\n'
         '        vertices,\n'
         '        UsesAlwaysAvailablePrograms() ? Oot3d::UberFragmentArtifacts()\n'
         '                                      : std::span<const Renderer3ds::PicaFragmentArtifact>{},\n'
         '        Renderer3ds::NativeFragmentArtifacts(), device);',
         '    const bool retunedLearned = vertices.empty();\n'
         '    if (retunedLearned && mPreparationQueue && UsesAlwaysAvailablePrograms())\n'
         '        vertices = mRetunedVertexFamily.Artifacts;\n'
         '    if (vertices.empty()) {\n'
         '        RetunedVertexFamilyOff(!UsesAlwaysAvailablePrograms() ? "mode" : !mPreparationQueue ? "no_queue"\n'
         '                                                                                            : "no_programs");\n'
         '        return;\n'
         '    }\n'
         '    std::vector<Item> items;\n'
         '    try {\n'
         '        items = Renderer3ds::PicaStartupProgramParts(\n'
         '            vertices,\n'
         '            UsesAlwaysAvailablePrograms() ? Oot3d::UberFragmentArtifacts()\n'
         '                                          : std::span<const Renderer3ds::PicaFragmentArtifact>{},\n'
         '            Renderer3ds::NativeFragmentArtifacts(), device);\n'
         '    } catch (const std::exception& exception) {\n'
         '        if (!retunedLearned) throw;\n'
         '        std::fprintf(stderr, "RETUNED_VERTEX_FAMILY state=rejected reason=%s\\n", exception.what());\n'
         '        RetunedVertexFamilyOff("rejected");\n'
         '        return;\n'
         '    }\n'
         '    if (retunedLearned) {\n'
         '        for (const auto& item : items) mRetunedVertexFamily.PreparedFragments.insert(item.Fragment.data());\n'
         '        BeginRetunedVertexFamilyPreparation();\n'
         '    }')
    edit(vulkan,
         '    const auto finished = [start, count = items.size(), samples](size_t failures) {',
         '    const auto finished = [start, count = items.size(), samples,\n'
         '                           retunedDone = RetunedVertexFamilyCompletion(retunedLearned)](size_t failures) {\n'
         '        retunedDone(failures);')
    # The device cannot link prepared parts at all: say so instead of returning silently.
    edit(vulkan,
         '    if (!mGraphicsPipelineLibrariesEnabled || !mNriPicaPipelineBridge.OwnedDrawsEnabled()) return;\n'
         '    // Every shader-bearing part',
         '    if (!mGraphicsPipelineLibrariesEnabled || !mNriPicaPipelineBridge.OwnedDrawsEnabled()) {\n'
         '        if (vertices.empty())\n'
         '            RetunedVertexFamilyOff(mGraphicsPipelineLibrariesEnabled ? "no_owned_draws" : "no_pipeline_libraries");\n'
         '        return;\n'
         '    }\n'
         '    // Every shader-bearing part')
    # A part that could not be created is not linked by draws (and does not end the family).
    edit(vulkan,
         '        mStartupPreparationThreads.emplace_back([this, prepare, progress, finished] {',
         '        mStartupPreparationThreads.emplace_back([this, prepare, progress, finished, retunedLearned] {')
    edit(vulkan,
         '                if (!prepare(progress->Items[index])) ++progress->Failures;',
         '                if (!prepare(progress->Items[index])) {\n'
         '                    ++progress->Failures;\n'
         '                    if (retunedLearned)\n'
         '                        ExcludeRetunedFailedPart(progress->Items[index].Vertex, progress->Items[index].Fragment);\n'
         '                }')
    edit(vulkan,
         '    const unsigned threads = std::clamp(std::thread::hardware_concurrency() / 2U, 2U, 9U) - 1U;',
         '    unsigned threads = std::clamp(std::thread::hardware_concurrency() / 2U, 2U, 9U) - 1U;\n'
         '#ifdef __ANDROID__\n'
         '    // Driver compilation of the large parts is memory hungry on a phone.\n'
         '    if (retunedLearned) threads = std::min(threads, 2U);\n'
         '#endif')

    # First launch: the host generates the family from the user's RomFS image
    # before the startup preparation, through two additions to the interface.
    interface = 'include/fast/renderer3ds/pica_program_preparation.h'
    edit(interface, '#include <span>', '#include <span>\n#include <string>')
    edit(interface,
         '    [[nodiscard]] virtual PicaPreparationStatus PreparationStatus() const { return {}; }',
         '    [[nodiscard]] virtual PicaPreparationStatus PreparationStatus() const { return {}; }\n'
         '    // ReTuned: a backend that records a device-built vertex family accepts\n'
         '    // vertex program sources generated from the user\'s own title.\n'
         '    [[nodiscard]] virtual bool WantsRetunedVertexPrograms() const { return false; }\n'
         '    virtual void SeedRetunedVertexPrograms(std::span<const std::string> sources) { (void)sources; }\n'
         '    // Thread-safe. What the start menu says about that preparation.\n'
         '    [[nodiscard]] virtual RetunedShaderNote RetunedShaderPreparationNote() const { return {}; }')
    edit(interface,
         '// Explicit loading boundary.',
         '// ReTuned: the device-built vertex family\'s preparation, for one line of status.\n'
         'struct RetunedShaderNote {\n'
         '    enum class State : uint8_t { None, Preparing, Ready, Off };\n'
         '    State Phase = State::None;\n'
         '    size_t Prepared = 0;\n'
         '    size_t Parts = 0;\n'
         '    size_t Failed = 0;\n'
         '    const char* Reason = ""; // Off: a few words for the player\n'
         '};\n\n'
         '// Explicit loading boundary.')
    edit(interface, '#include <cstddef>', '#include <cstddef>\n#include <cstdint>')
    runtime = Path(root) / 'tools/oot3d/native_game_runtime'
    (runtime / 'retuned_vertex_family_seed_parse.h').write_text((assets / 'vertex_family_seed_parse.h').read_text())
    (runtime / 'retuned_vertex_family_seed.h').write_text((assets / 'vertex_family_seed.h').read_text())

    def edit_host(name, before, after):
        path = runtime / name
        text = path.read_text()
        if after in text:
            return
        if text.count(before) != 1:
            raise ValueError('Vertex family host context changed: ' + name)
        path.write_text(text.replace(before, after))

    def edit_setup(before, after):
        edit_host('oot3d_native_a32_window_setup.cpp', before, after)

    # One line on the start menu while the family is prepared (the frontends call it).
    edit_host('oot3d_native_preparation_screen.h',
              '    void Draw(const Fast::Renderer3ds::PicaPreparationStatus& status) const;',
              '    void Draw(const Fast::Renderer3ds::PicaPreparationStatus& status) const;\n'
              '    // ReTuned: one line at the bottom of this ImGui frame.\n'
              '    void DrawRetunedShaderNote(const Fast::Renderer3ds::RetunedShaderNote& note, Clock::time_point now);')
    edit_host('oot3d_native_preparation_screen.h',
              '    Clock::time_point mFirstFramesStart{};',
              '    Clock::time_point mFirstFramesStart{};\n'
              '    Clock::time_point mRetunedReadySince{};\n'
              '    bool mRetunedReadySeen = false;')
    edit_host('oot3d_native_preparation_screen.cpp',
              '} // namespace Oot3dNativeGame',
              (assets / 'vertex_family_note.inc').read_text() + '\n} // namespace Oot3dNativeGame')

    edit_setup('#include "oot3d_native_direct_aot.h"',
               '#include "oot3d_native_direct_aot.h"\n#include "retuned_vertex_family_seed.h"')
    edit_setup('    programPreparation->PrepareNativePicaPrograms(\n'
               '        Oot3dNativeGame::NativePicaVertexProgramFamily());',
               '    if (manifest.has_value())\n'
               '      Oot3dNativeGame::SeedRetunedVertexFamily(\n'
               '          *programPreparation, manifest->RomFsImagePath,\n'
               '          manifest->RomFsImageOffset, manifest->RomFsImageSize);\n'
               '    programPreparation->PrepareNativePicaPrograms(\n'
               '        Oot3dNativeGame::NativePicaVertexProgramFamily());')
