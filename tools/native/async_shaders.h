// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// ReTuned: draw objects as soon as their shaders are ready instead of freezing.
//
// A draw whose specialized program or pipeline is still being prepared on a
// background thread, and that has no always-available program to fall back
// on, used to finish that work on the render thread: a freeze of up to half
// a second the first time a material appears. With this policy such a draw
// is left out of the frame until its pipeline exists, so the object appears
// a moment late instead. Draws whose result outlives the frame, or that
// later draws depend on, still wait as before.
//
// This file is the policy only (no renderer types), so it is unit tested.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string_view>
#include <unordered_map>

namespace Retuned::AsyncShaders {

inline constexpr char kSwitchOffName[] = "retuned_async_shaders.off";
// A pending draw is skipped for at most this long (while it keeps being
// submitted); then it waits for its pipeline like before.
inline constexpr std::chrono::milliseconds kDeadline{8000};

struct Switch {
    bool Enabled = false;
    const char* Reason = "platform";
};

// environment: RETUNED_ASYNC_SHADERS or null. The marker file (the settings
// panel's switch) wins over the environment; only Android is on by default.
constexpr Switch ResolveSwitch(const char* environment, bool markerFile, bool platformDefault) noexcept {
    const std::string_view value = environment != nullptr ? environment : "";
    if (markerFile) return {false, "switch"};
    if (value == "0") return {false, "env"};
    if (value == "1") return {true, "env"};
    return platformDefault ? Switch{true, "default"} : Switch{false, "platform"};
}

// What the renderer knows about a draw that found no pipeline to use.
struct DrawFacts {
    // Its specialized program, or that program's pipeline, is being prepared
    // on a preparation thread (and will be found ready by a later frame).
    bool Pending = false;
    bool NativeMemoryOnly = false;      // replayed into guest memory, which the guest reads back
    uint8_t FragmentOperationMode = 0;  // 0: default; others write shadow or gas data
    bool SceneDraw = false;
    uint8_t Layer = 0;                  // 0 unknown, 1 opaque world, 2 transparent world, 3 atmosphere, 4 UI
    uint8_t ColorWriteMask = 0;         // PICA: R, G, B, A
    bool StencilWrites = false;         // stencil test enabled with a write mask
    bool NativeProjectedShadow = false;
    bool MainSceneTarget = false;       // the top screen's own framebuffer, redrawn every frame
};

enum class Reason : uint8_t {
    Eligible,
    NotPending,       // nothing in the background would ever make it ready
    NativeMemory,
    FragmentOperation,
    NotScene,
    Layer,
    NoColorWrite,     // depth or alpha only: later draws read what it leaves
    StencilWrite,
    ProjectedShadow,
    OffscreenTarget,  // may be sampled by later frames
    Count,
};

constexpr Reason Classify(const DrawFacts& draw) noexcept {
    if (!draw.Pending) return Reason::NotPending;
    if (draw.NativeMemoryOnly) return Reason::NativeMemory;
    if (draw.FragmentOperationMode != 0U) return Reason::FragmentOperation;
    if (!draw.SceneDraw) return Reason::NotScene;
    if (draw.Layer == 0U || draw.Layer >= 4U) return Reason::Layer;
    if ((draw.ColorWriteMask & 0x7U) == 0U) return Reason::NoColorWrite;
    if (draw.StencilWrites) return Reason::StencilWrite;
    if (draw.NativeProjectedShadow) return Reason::ProjectedShadow;
    if (!draw.MainSceneTarget) return Reason::OffscreenTarget;
    return Reason::Eligible;
}

enum class Decision : uint8_t { Skip, Block };

// How long each pending program or pipeline has been skipped, in wall-clock
// time. Render thread only.
class PendingTracker {
  public:
    using Clock = std::chrono::steady_clock;

    // key: the pending pipeline, or the pending program while its pipeline
    // cannot be requested yet. parent: the program of a pending pipeline (0
    // if none), whose waiting time the pipeline inherits so the two phases
    // share one deadline. frame: any counter that changes every frame.
    Decision Observe(uint64_t key, uint64_t parent, Clock::time_point now, uint64_t frame) {
        auto found = mPending.find(key);
        if (found == mPending.end()) {
            if (mPending.size() >= kMaximumEntries) Prune(now);
            auto first = now;
            if (const auto inherited = mPending.find(parent); parent != 0U && inherited != mPending.end() &&
                Continuous(inherited->second, now, frame))
                first = inherited->second.First;
            found = mPending.emplace(key, Entry{first, now, frame}).first;
        } else if (!Continuous(found->second, now, frame)) {
            // Not submitted for a while (off screen, app in the background):
            // that time is not a wait anyone saw.
            found->second.First = now;
        }
        auto& entry = found->second;
        entry.Last = now;
        entry.LastFrame = frame;
        const auto age = now - entry.First;
        mLongest = std::max(mLongest, age);
        if (age < kDeadline) return Decision::Skip;
        // One wait a frame: several pipelines past their deadline at once
        // (a compile queue that stopped) must not add up to one long freeze.
        if (mBlocked && mBlockFrame == frame) return Decision::Skip;
        mBlocked = true;
        mBlockFrame = frame;
        mPending.erase(found);
        return Decision::Block;
    }

    // The longest wait seen since the last call (for the statistics line).
    [[nodiscard]] double TakeLongestMilliseconds() noexcept {
        const double milliseconds = std::chrono::duration<double, std::milli>(mLongest).count();
        mLongest = {};
        return milliseconds;
    }
    [[nodiscard]] size_t Size() const noexcept { return mPending.size(); }
    void Clear() noexcept {
        mPending.clear();
        mBlocked = false;
        mLongest = {};
    }

  private:
    struct Entry {
        Clock::time_point First;
        Clock::time_point Last;
        uint64_t LastFrame = 0;
    };
    static constexpr size_t kMaximumEntries = 512U;
    static constexpr std::chrono::milliseconds kGap{2000};
    static constexpr uint64_t kGapFrames = 8U;
    static constexpr std::chrono::milliseconds kPause{20000};

    // A slow frame must not restart the clock, so a few frames bridge a gap
    // in time, unless it is long enough to be a pause and not a frame.
    static bool Continuous(const Entry& entry, Clock::time_point now, uint64_t frame) noexcept {
        const auto gap = now - entry.Last;
        return gap <= kGap || (frame - entry.LastFrame <= kGapFrames && gap <= kPause);
    }
    void Prune(Clock::time_point now) {
        for (auto entry = mPending.begin(); entry != mPending.end();)
            entry = now - entry->second.Last > kGap ? mPending.erase(entry) : std::next(entry);
        if (mPending.size() >= kMaximumEntries) mPending.clear();
    }

    std::unordered_map<uint64_t, Entry> mPending;
    Clock::duration mLongest{};
    uint64_t mBlockFrame = 0;
    bool mBlocked = false;
};

// Counters since the last statistics line. Render thread only.
struct Counters {
    uint64_t SkippedDraws = 0;
    uint64_t DeadlineBlocks = 0;
    uint64_t IneligibleBlocks = 0;
    std::array<uint64_t, static_cast<size_t>(Reason::Count)> Ineligible{};
};

struct Runtime {
    bool Enabled = false;
    PendingTracker Pending;
    Counters Stats;
    // Draws left out since the renderer started: written on the render
    // thread, read by the host (is the picture it is about to show whole?).
    std::atomic<uint64_t> SkippedTotal{0};
};

} // namespace Retuned::AsyncShaders
