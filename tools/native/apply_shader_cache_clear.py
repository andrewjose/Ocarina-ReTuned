"""Test option: start once without the generated shader caches (shader_cache_clear.h)."""
from pathlib import Path


def apply(root):
    base = Path(root) / 'runtime/three_ds_recomp'
    (base / 'include/fast/renderer3ds/retuned_shader_cache_clear.h').write_text(
        Path(__file__).with_name('shader_cache_clear.h').read_text())
    path = base / 'src/fast/backends/gfx_vulkan_lifecycle.cpp'
    source = path.read_text()
    # Before anything reads a cache: the SPIR-V caches are configured here, the
    # pipeline caches and the vertex family are loaded further down.
    before = '    mValidationTelemetry.Reset();\n    ConfigureNativePicaAotShaders();'
    after = ('    mValidationTelemetry.Reset();\n'
             '    try {\n'
             '        const std::string_view retunedGenerated[] = {\n'
             '            "pipeline_cache.bin", Renderer3ds::kNriPipelineCacheFilename,\n'
             '            Retuned::VertexFamilyFile::kName, Retuned::VertexFamilyFile::kAttemptsName,\n'
             '            "retuned_vertex_family.attempts"}; // the last: the first test builds\' count\n'
             '        const auto cleared = Retuned::ShaderCacheClear::ClearIfRequested(\n'
             '            VulkanShaderCacheDirectory(), retunedGenerated);\n'
             '        if (cleared.Requested)\n'
             '            std::fprintf(stderr, "RETUNED_CLEAR_CACHES files=%zu failed=%zu\\n", cleared.Files, cleared.Failed);\n'
             '    } catch (...) {\n'
             '    }\n'
             '    ConfigureNativePicaAotShaders();')
    include = '#include "fast/renderer3ds/retuned_shader_cache_clear.h"\n'
    if after not in source:
        if source.count(before) != 1:
            raise ValueError('Shader cache clearing context changed')
        source = source.replace(before, after)
    if include not in source:
        source = include + source
    path.write_text(source)
