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
    return 0;
}
