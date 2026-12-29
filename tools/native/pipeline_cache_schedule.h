// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// ReTuned: when the pipeline caches are written during play.
// Serializing a driver's cache and writing it costs CPU and storage time, so
// it waits for a quiet moment: the caches are saved once new pipelines have
// stopped appearing, not while a new area is still compiling its own.
#include <chrono>
#include <cstdint>

namespace Retuned {

// Android: the nice value of the preparation and checkpoint threads (the
// game, audio and render threads stay at 0). The preparation queue's patch
// carries the same number.
inline constexpr int kBackgroundWorkerNice = 8;

class CheckpointSchedule {
  public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::seconds kInterval{120}; // between writes
    static constexpr std::chrono::seconds kQuiet{5};      // without a new pipeline
    static constexpr std::chrono::seconds kLatest{300};   // unsaved pipelines never wait longer

    explicit CheckpointSchedule(Clock::time_point start = Clock::now()) noexcept : mLastWrite(start) {}

    // Every frame. creations: pipelines created so far (never decreases).
    void Observe(Clock::time_point now, uint64_t creations) noexcept {
        if (creations == mSeen) return;
        mSeen = creations;
        mLastChange = now;
        if (!mDirty) {
            mDirty = true;
            mDirtySince = now;
        }
    }
    // Something was created since the last write.
    [[nodiscard]] bool Dirty() const noexcept { return mDirty; }
    [[nodiscard]] bool Due(Clock::time_point now) const noexcept {
        if (!mDirty) return false;
        return (now - mLastWrite >= kInterval && now - mLastChange >= kQuiet) || now - mDirtySince >= kLatest;
    }
    // A write of everything observed so far begins.
    void Written(Clock::time_point now) noexcept {
        mDirty = false;
        mLastWrite = now;
    }

  private:
    Clock::time_point mLastWrite, mLastChange{}, mDirtySince{};
    uint64_t mSeen = 0;
    bool mDirty = false;
};

} // namespace Retuned
