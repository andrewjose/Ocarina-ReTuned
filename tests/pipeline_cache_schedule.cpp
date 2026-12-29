#include "../tools/native/pipeline_cache_schedule.h"
#include <cassert>

using Retuned::CheckpointSchedule;
using Clock = CheckpointSchedule::Clock;

int main() {
    const auto t0 = Clock::time_point{} + std::chrono::hours(1);
    const auto at = [&](long long seconds) { return t0 + std::chrono::seconds(seconds); };
    {
        // Nothing created: never due, however often it is asked.
        CheckpointSchedule schedule(at(0));
        for (long long s = 0; s < 1000; s += 7) {
            schedule.Observe(at(s), 0);
            assert(!schedule.Dirty() && !schedule.Due(at(s)));
        }
        // Asking did not move the interval: pipelines that appear now are
        // written five quiet seconds later, not an interval later.
        schedule.Observe(at(1000), 3);
        assert(schedule.Dirty() && !schedule.Due(at(1000)) && !schedule.Due(at(1004)) && schedule.Due(at(1005)));
    }
    {
        // Startup: nothing before the interval, then once the creations stop.
        CheckpointSchedule schedule(at(0));
        for (long long s = 1; s <= 118; ++s) {
            schedule.Observe(at(s), static_cast<uint64_t>(s));
            assert(!schedule.Due(at(s)));
        }
        schedule.Observe(at(119), 118);
        assert(!schedule.Due(at(119)) && !schedule.Due(at(120)) && !schedule.Due(at(122)) && schedule.Due(at(123)));
        schedule.Written(at(123));
        assert(!schedule.Dirty() && !schedule.Due(at(500)));
        // New pipelines right after a write wait for the interval.
        schedule.Observe(at(130), 119);
        assert(!schedule.Due(at(140)) && !schedule.Due(at(242)) && schedule.Due(at(243)));
    }
    {
        // Never quiet (a new pipeline every two seconds): written after five
        // minutes of unsaved pipelines at the latest.
        CheckpointSchedule schedule(at(0));
        uint64_t creations = 0;
        long long s = 10;
        for (; s < 310; s += 2) {
            schedule.Observe(at(s), ++creations);
            assert(!schedule.Due(at(s)));
        }
        schedule.Observe(at(s), ++creations);
        assert(schedule.Due(at(s)));
        schedule.Written(at(s));
        // What is created while that write runs makes the next one.
        schedule.Observe(at(s + 1), ++creations);
        assert(schedule.Dirty() && !schedule.Due(at(s + 100)) && schedule.Due(at(s + 120)));
    }
    return 0;
}
