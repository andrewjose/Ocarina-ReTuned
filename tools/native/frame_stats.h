// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// ReTuned: what a stutter looks like in numbers, for a test log.
// Frame pacing as the render thread sees it (wall time from one frame start
// to the next) and how often the audio output ran dry. Pure bookkeeping: the
// renderer and the host print the lines.
#include <algorithm>
#include <chrono>
#include <cstdint>

namespace Retuned {

// One reporting interval of frame times.
class FrameWindow {
  public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::seconds kInterval{30};

    // At every frame start. counted: the frame that just ended drew the game
    // (not the start menu, a preparation screen or an empty frame).
    void Frame(Clock::time_point now, bool counted) noexcept {
        if (!mStarted) {
            mStarted = true;
            mWindowStart = now;
        }
        if (mHasLast && counted) {
            const double milliseconds = std::chrono::duration<double, std::milli>(now - mLast).count();
            ++Frames;
            TotalMilliseconds += milliseconds;
            WorstMilliseconds = std::max(WorstMilliseconds, milliseconds);
            Over50 += milliseconds > 50.0 ? 1U : 0U;
            Over100 += milliseconds > 100.0 ? 1U : 0U;
            Over250 += milliseconds > 250.0 ? 1U : 0U;
        }
        mLast = now;
        mHasLast = true;
    }
    // The app went to the background: the time until its next frame is not a frame.
    void Suspend() noexcept { mHasLast = false; }

    [[nodiscard]] bool Due(Clock::time_point now) const noexcept { return mStarted && now - mWindowStart >= kInterval; }
    [[nodiscard]] double Seconds(Clock::time_point now) const noexcept {
        return mStarted ? std::chrono::duration<double>(now - mWindowStart).count() : 0.0;
    }
    [[nodiscard]] double AverageMilliseconds() const noexcept {
        return Frames != 0U ? TotalMilliseconds / static_cast<double>(Frames) : 0.0;
    }
    // Starts the next interval; the last frame time is kept.
    void Reset(Clock::time_point now) noexcept {
        Frames = Over50 = Over100 = Over250 = 0;
        TotalMilliseconds = WorstMilliseconds = 0.0;
        mWindowStart = now;
    }

    uint64_t Frames = 0, Over50 = 0, Over100 = 0, Over250 = 0;
    double TotalMilliseconds = 0.0, WorstMilliseconds = 0.0;

  private:
    Clock::time_point mWindowStart{}, mLast{};
    bool mStarted = false, mHasLast = false;
};

// Render-thread time spent waiting for shader work, since the last line.
struct ShaderWaits {
    uint64_t BlockedDraws = 0, CoverageBlocks = 0;
    double BlockedMilliseconds = 0.0, MaximumBlockedMilliseconds = 0.0;

    void Blocked(double milliseconds) noexcept {
        ++BlockedDraws;
        BlockedMilliseconds += milliseconds;
        MaximumBlockedMilliseconds = std::max(MaximumBlockedMilliseconds, milliseconds);
    }
    // The outline coverage pipeline is acquired with the draw already under
    // way: only a wait long enough to be a compile is one.
    void Coverage(double milliseconds) noexcept {
        if (milliseconds < 1.0) return;
        ++CoverageBlocks;
        Blocked(milliseconds);
    }
};

// Reports the audio output's underrun counter at most every ten seconds, and
// only when it moved.
class AudioUnderrunLog {
  public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::seconds kInterval{10};

    // True when a line is due; fresh is the count since the last line.
    bool Take(Clock::time_point now, uint64_t underruns, uint64_t& fresh) noexcept {
        if (!mStarted) {
            mStarted = true;
            mNext = now + kInterval;
            return false;
        }
        if (now < mNext) return false;
        mNext = now + kInterval;
        if (underruns == mReported) return false;
        // A counter that restarted (a new audio device) reports its own count.
        fresh = underruns > mReported ? underruns - mReported : underruns;
        mReported = underruns;
        return true;
    }

  private:
    Clock::time_point mNext{};
    uint64_t mReported = 0;
    bool mStarted = false;
};

} // namespace Retuned
