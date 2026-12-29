#include "../tools/native/frame_stats.h"
#include <cassert>

using namespace Retuned;
using Clock = FrameWindow::Clock;
using std::chrono::milliseconds;

int main() {
    const auto t0 = Clock::time_point{} + std::chrono::hours(1);
    const auto at = [&](long long ms) { return t0 + milliseconds(ms); };
    {
        FrameWindow window;
        assert(!window.Due(at(0)) && window.Seconds(at(0)) == 0.0);
        window.Frame(at(0), true);   // no earlier frame: nothing to measure
        window.Frame(at(16), true);
        window.Frame(at(32), true);
        window.Frame(at(92), true);  // 60 ms
        window.Frame(at(392), true); // 300 ms
        window.Frame(at(408), false); // the frame before it was the menu's: not counted
        window.Frame(at(424), true);
        assert(window.Frames == 5U && window.Over50 == 2U && window.Over100 == 1U && window.Over250 == 1U);
        assert(window.WorstMilliseconds == 300.0 && window.AverageMilliseconds() == (16 + 16 + 60 + 300 + 16) / 5.0);
        // The app in the background: the pause is not a frame, the next interval is.
        window.Suspend();
        window.Frame(at(60000), true);
        window.Frame(at(60016), true);
        assert(window.Frames == 6U && window.WorstMilliseconds == 300.0);
        assert(window.Due(at(60016)) && !window.Due(at(29999)) && window.Due(at(30000)));
        assert(window.Seconds(at(60016)) > 60.0);
        window.Reset(at(60016));
        assert(window.Frames == 0U && window.WorstMilliseconds == 0.0 && window.AverageMilliseconds() == 0.0);
        assert(!window.Due(at(60016)) && window.Due(at(90016)));
        // The last frame time survives the reset: no frame is lost between lines.
        window.Frame(at(60116), true);
        assert(window.Frames == 1U && window.Over50 == 1U && window.Over100 == 0U);
    }
    {
        ShaderWaits waits;
        waits.Blocked(120.0);
        waits.Blocked(30.0);
        waits.Coverage(0.2); // found ready
        waits.Coverage(80.0);
        assert(waits.BlockedDraws == 3U && waits.CoverageBlocks == 1U);
        assert(waits.BlockedMilliseconds == 230.0 && waits.MaximumBlockedMilliseconds == 120.0);
        // A link is not a block; a background request that compiled in the call is one.
        waits.UberLink(0.4);
        waits.UberLink(3.5);
        waits.UberLink(1.0);
        assert(waits.MaximumUberLinkMilliseconds == 3.5 && waits.BlockedDraws == 3U);
        waits.RawVulkan(300.0);
        assert(waits.RawVulkanBlocks == 1U && waits.BlockedDraws == 4U && waits.CoverageBlocks == 1U);
        assert(waits.BlockedMilliseconds == 530.0 && waits.MaximumBlockedMilliseconds == 300.0);
        waits = {};
        assert(waits.MaximumUberLinkMilliseconds == 0.0 && waits.RawVulkanBlocks == 0U);
    }
    {
        AudioUnderrunLog log;
        uint64_t fresh = 99;
        assert(!log.Take(at(0), 3, fresh));      // starts the interval
        assert(!log.Take(at(5000), 3, fresh));   // too soon
        assert(log.Take(at(10000), 3, fresh) && fresh == 3U);
        assert(!log.Take(at(20000), 3, fresh));  // unchanged: no line
        assert(!log.Take(at(21000), 9, fresh));  // changed, but the interval restarted at 20 s
        assert(log.Take(at(30000), 9, fresh) && fresh == 6U);
        assert(log.Take(at(40000), 2, fresh) && fresh == 2U); // the counter restarted
    }
    {
        // Callbacks every 15.6 ms; one comes 40 ms late.
        AudioSharedStats stats;
        const int64_t period = 15644000;
        int64_t now = 1000000000;
        for (int i = 0; i < 10; ++i) stats.Callback(now += period, period);
        stats.Callback(now += 40000000, period);
        stats.Callback(now += 2 * period, period); // exactly two periods: not late
        stats.Ring(1, 200, 32728, 32000, 5);
        const AudioTotals totals = stats.Read();
        assert(totals.Callbacks == 12U && totals.LateCallbacks == 1U);
        assert(totals.Overflows == 1U && totals.DroppedFrames == 200U && totals.ClippedSamples == 5U);
        assert(stats.TakeMaximumGapMicroseconds() == 40000U && stats.TakeMaximumGapMicroseconds() == 0U);
        // After a deliberate stop the first callback is not measured.
        stats.Restart();
        stats.Callback(now += 5000000000LL, period);
        assert(stats.Read().LateCallbacks == 1U && stats.TakeMaximumGapMicroseconds() == 0U);
    }
    {
        AudioStatsLog log;
        AudioLine line;
        AudioTotals totals;
        assert(!log.Take(at(0), totals, line));     // starts the interval
        totals.PushedFrames = 327285;
        totals.RenderedFrames = 327280;
        assert(!log.Take(at(10000), totals, line)); // nothing wrong: wait for the minute
        totals.PushedFrames = 6 * 327285;
        totals.RenderedFrames = 6 * 327280;
        assert(log.Take(at(60000), totals, line));
        assert(line.Seconds == 60.0 && line.ProducedHz == 32728.5 && line.ConsumedHz == 32728.0);
        assert(line.Fresh.Underruns == 0U && line.Fresh.Overflows == 0U);
        totals.LateCallbacks = 3;
        totals.Underruns = 2;
        assert(!log.Take(at(65000), totals, line)); // too soon
        assert(log.Take(at(70000), totals, line) && line.Fresh.LateCallbacks == 3U && line.Fresh.Underruns == 2U);
        assert(line.Seconds == 10.0 && line.ProducedHz == 0.0);
        totals = {};
        totals.Overflows = 1; // the counters restarted with a new device
        assert(log.Take(at(80000), totals, line) && line.Fresh.Overflows == 1U && line.Totals.Underruns == 0U);
    }
    return 0;
}
