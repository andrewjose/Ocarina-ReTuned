"""Persist the Vulkan and NRI pipeline caches during play, not only at shutdown."""
from pathlib import Path

BACKGROUND_BEFORE = 'CheckVk(vkDeviceWaitIdle(mDevice),"vkDeviceWaitIdle(background)");\n}'
BACKGROUND_AFTER = ('CheckVk(vkDeviceWaitIdle(mDevice),"vkDeviceWaitIdle(background)");\n'
                    '    CheckpointPipelineCaches(true);\n}')
DECLARATION = '    void CheckpointPipelineCaches(bool force = false);'


def hook_background(root):
    """Flush when the mobile lifecycle gate idles the GPU. Safe in either apply order."""
    base = Path(root) / 'runtime/three_ds_recomp'
    header = base / 'include/fast/backends/gfx_vulkan.h'
    source = base / 'src/fast/backends/gfx_vulkan.cpp'
    text = source.read_text()
    if DECLARATION not in header.read_text() or BACKGROUND_AFTER in text:
        return
    if text.count(BACKGROUND_BEFORE) == 1:
        source.write_text(text.replace(BACKGROUND_BEFORE, BACKGROUND_AFTER))


def lower_preparation_priority(base):
    """Android: preparation threads run below the game, audio and render threads (upstream: Windows only)."""
    path = base / 'src/fast/renderer3ds/pica_preparation_queue.cpp'
    source = path.read_text()
    include = '#include <exception>\n'
    includes = (include + '\n#ifdef __ANDROID__\n#include <atomic>\n#include <cerrno>\n'
                '#include <sys/resource.h>\n#include <unistd.h>\n#endif\n')
    before = ('    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);\n'
              '#endif\n')
    after = before + (
        '#ifdef __ANDROID__\n'
        '    // A nice value belongs to the thread here; the game, audio and render\n'
        '    // threads stay at the default of 0.\n'
        '    if (setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), 8) != 0) {\n'
        '        static std::atomic<bool> logged{false};\n'
        '        if (!logged.exchange(true))\n'
        '            std::fprintf(stderr, "RETUNED_PREPARATION_PRIORITY state=unchanged errno=%d\\n", errno);\n'
        '    }\n'
        '#endif\n')
    if after in source:
        return
    if source.count(before) != 1 or source.count(include) != 1:
        raise ValueError('Preparation thread priority context changed')
    path.write_text(source.replace(before, after).replace(include, includes))


def apply(root):
    base = Path(root) / 'runtime/three_ds_recomp'

    def edit(name, before, after):
        path = base / name
        source = path.read_text()
        if after in source:
            return
        if source.count(before) != 1:
            raise ValueError('Pipeline cache checkpoint context changed: ' + name)
        path.write_text(source.replace(before, after))

    header = 'include/fast/backends/gfx_vulkan.h'
    edit(header, '    void StorePipelineCache();',
         '    void StorePipelineCache();\n' + DECLARATION + '\n'
         '    void JoinPipelineCacheCheckpoint();\n'
         '    void WritePipelineCacheCheckpoint(const std::filesystem::path& path,\n'
         '                                      const std::filesystem::path& nriPath);')
    edit(header, '    VkPipelineCache mPipelineCache = VK_NULL_HANDLE;',
         '    VkPipelineCache mPipelineCache = VK_NULL_HANDLE;\n'
         '    std::thread mPipelineCacheCheckpointThread;\n'
         '    std::atomic<bool> mPipelineCacheCheckpointBusy{false};\n'
         '    Retuned::CheckpointSchedule mPipelineCacheCheckpointSchedule;')
    (base / 'include/fast/renderer3ds/retuned_pipeline_cache_schedule.h').write_text(
        Path(__file__).with_name('pipeline_cache_schedule.h').read_text())
    edit(header, '#include <span>', '#include <span>\n#include "fast/renderer3ds/retuned_pipeline_cache_schedule.h"')
    if '#include <filesystem>' not in (base / header).read_text():
        edit(header, '#include <atomic>', '#include <atomic>\n#include <filesystem>')
    source = 'src/fast/backends/'
    (base / source / 'retuned_pipeline_cache_checkpoint.inc').write_text(
        Path(__file__).with_name('pipeline_cache_checkpoint.inc').read_text())
    edit(source + 'gfx_vulkan_device.cpp', 'void GfxRenderingAPIVulkan::StartPresentWorker() {',
         '#include "retuned_pipeline_cache_checkpoint.inc"\n\n'
         'void GfxRenderingAPIVulkan::StartPresentWorker() {')
    # The slot's fence has been waited for: a frame boundary on the render thread.
    edit(source + 'gfx_vulkan_frame.cpp', '    mScanoutProbe.Consume(mCurrentFrame);',
         '    mScanoutProbe.Consume(mCurrentFrame);\n    CheckpointPipelineCaches();')
    # The final store owns both files: no checkpoint may still be writing them.
    edit(source + 'gfx_vulkan_lifecycle.cpp', '        StorePipelineCache();',
         '        JoinPipelineCacheCheckpoint();\n        StorePipelineCache();')
    hook_background(root)
    lower_preparation_priority(base)
