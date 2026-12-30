#include "../tools/native/async_shaders.h"
#include <cassert>
#include <string_view>

using namespace Retuned::AsyncShaders;
using Clock = PendingTracker::Clock;
using std::chrono::milliseconds;

static DrawFacts Eligible() {
    DrawFacts draw;
    draw.Pending = true;
    draw.SceneDraw = true;
    draw.Layer = 1;
    draw.ColorWriteMask = 0xf;
    draw.MainSceneTarget = true;
    return draw;
}

int main() {
    // Switch: the marker file wins, then the environment, then the platform.
    assert(ResolveSwitch(nullptr, false, true).Enabled && std::string_view(ResolveSwitch(nullptr, false, true).Reason) == "default");
    assert(!ResolveSwitch(nullptr, false, false).Enabled && std::string_view(ResolveSwitch(nullptr, false, false).Reason) == "platform");
    assert(!ResolveSwitch("0", false, true).Enabled && std::string_view(ResolveSwitch("0", false, true).Reason) == "env");
    assert(ResolveSwitch("1", false, false).Enabled);
    assert(!ResolveSwitch("1", true, true).Enabled && std::string_view(ResolveSwitch("1", true, true).Reason) == "switch");
    assert(ResolveSwitch("", false, true).Enabled && ResolveSwitch("yes", false, true).Enabled);

    // Eligibility: every condition that makes a draw wait as before.
    assert(Classify(Eligible()) == Reason::Eligible);
    for (uint8_t layer : {uint8_t{1}, uint8_t{2}, uint8_t{3}}) {
        auto draw = Eligible();
        draw.Layer = layer;
        assert(Classify(draw) == Reason::Eligible);
    }
    const auto with = [](auto change) {
        auto draw = Eligible();
        change(draw);
        return Classify(draw);
    };
    assert(with([](DrawFacts& d) { d.Pending = false; }) == Reason::NotPending);
    assert(with([](DrawFacts& d) { d.NativeMemoryOnly = true; }) == Reason::NativeMemory);
    assert(with([](DrawFacts& d) { d.FragmentOperationMode = 3; }) == Reason::FragmentOperation);
    assert(with([](DrawFacts& d) { d.SceneDraw = false; }) == Reason::NotScene);
    assert(with([](DrawFacts& d) { d.Layer = 0; }) == Reason::Layer);
    assert(with([](DrawFacts& d) { d.Layer = 4; }) == Reason::Layer);
    assert(with([](DrawFacts& d) { d.ColorWriteMask = 0; }) == Reason::NoColorWrite);
    assert(with([](DrawFacts& d) { d.ColorWriteMask = 0x8; }) == Reason::NoColorWrite); // alpha only
    assert(with([](DrawFacts& d) { d.ColorWriteMask = 0x1; }) == Reason::Eligible);
    assert(with([](DrawFacts& d) { d.StencilWrites = true; }) == Reason::StencilWrite);
    assert(with([](DrawFacts& d) { d.NativeProjectedShadow = true; }) == Reason::ProjectedShadow);
    assert(with([](DrawFacts& d) { d.MainSceneTarget = false; }) == Reason::OffscreenTarget);

    // st5: a NativeFrame replay is judged like a presented draw; a DependencyFlush keeps waiting.
    {
        static_assert(!WaitsForGuestMemory(false, false));  // presented sequence
        static_assert(!WaitsForGuestMemory(false, true));   // flag without the purpose changes nothing
        static_assert(WaitsForGuestMemory(true, false));    // DependencyFlush
        static_assert(!WaitsForGuestMemory(true, true));    // NativeFrame
        const auto classify = [](bool nativeMemoryOnly, bool canonicalReplay, auto change) {
            auto draw = Eligible();
            change(draw);
            draw.NativeMemoryOnly = WaitsForGuestMemory(nativeMemoryOnly, canonicalReplay);
            return Classify(draw);
        };
        const auto world = [](DrawFacts&) {};
        const auto ui = [](DrawFacts& d) { d.Layer = 4; };
        const auto offscreen = [](DrawFacts& d) { d.MainSceneTarget = false; };
        assert(classify(true, true, world) == Reason::Eligible);        // canonical replay, world draw
        assert(classify(true, true, ui) == Reason::Layer);              // canonical replay, UI keeps blocking
        assert(classify(true, true, offscreen) == Reason::OffscreenTarget);
        assert(classify(true, false, world) == Reason::NativeMemory);   // DependencyFlush
        assert(classify(true, false, ui) == Reason::NativeMemory);
        assert(classify(false, false, world) == Reason::Eligible);      // presentation, as in st4
        // The flag is a plain default-off member of the runtime.
        assert(!Runtime{}.CanonicalReplay);
    }

    const auto t0 = Clock::time_point{} + std::chrono::hours(1);
    const auto at = [&](long long ms) { return t0 + milliseconds(ms); };
    {
        // Wall-clock deadline at 60 frames a second: skip, then one wait.
        PendingTracker tracker;
        uint64_t frame = 0;
        long long ms = 0;
        for (; ms < kDeadline.count(); ms += 16) assert(tracker.Observe(7, 0, at(ms), ++frame) == Decision::Skip);
        assert(tracker.Observe(7, 0, at(ms), ++frame) == Decision::Block);
        assert(tracker.Size() == 0U);
        const double longest = tracker.TakeLongestMilliseconds();
        assert(longest >= 8000.0 && longest < 8100.0 && tracker.TakeLongestMilliseconds() == 0.0);
    }
    {
        // The same deadline at four frames a second: time decides, not frames.
        PendingTracker tracker;
        uint64_t frame = 0;
        long long ms = 0;
        for (; ms < kDeadline.count(); ms += 250) assert(tracker.Observe(7, 0, at(ms), ++frame) == Decision::Skip);
        assert(tracker.Observe(7, 0, at(ms), ++frame) == Decision::Block);
    }
    {
        // A draw submitted many times a frame is one wait, and a frame of
        // three seconds does not restart it.
        PendingTracker tracker;
        for (int repeat = 0; repeat < 5; ++repeat) assert(tracker.Observe(7, 0, at(0), 1) == Decision::Skip);
        assert(tracker.Observe(7, 0, at(3000), 2) == Decision::Skip);
        assert(tracker.Observe(7, 0, at(6000), 3) == Decision::Skip);
        assert(tracker.Observe(7, 0, at(9000), 4) == Decision::Block);
    }
    {
        // At most one wait a second; the others go on skipping and take theirs
        // later, never one in every frame.
        PendingTracker tracker;
        for (uint64_t key = 1; key <= 3; ++key) assert(tracker.Observe(key, 0, at(0), 1) == Decision::Skip);
        for (long long ms = 1000; ms < 8000; ms += 1000)
            for (uint64_t key = 1; key <= 3; ++key)
                assert(tracker.Observe(key, 0, at(ms), 1U + static_cast<uint64_t>(ms / 1000)) == Decision::Skip);
        assert(tracker.Observe(1, 0, at(8000), 100) == Decision::Block);
        assert(tracker.Observe(2, 0, at(8000), 100) == Decision::Skip);
        assert(tracker.Observe(3, 0, at(8000), 100) == Decision::Skip);
        assert(tracker.Observe(2, 0, at(8016), 101) == Decision::Skip);
        assert(tracker.Observe(3, 0, at(8016), 101) == Decision::Skip);
        assert(tracker.Observe(2, 0, at(8999), 160) == Decision::Skip);
        assert(tracker.Observe(2, 0, at(9000), 161) == Decision::Block);
        assert(tracker.Observe(3, 0, at(9000), 161) == Decision::Skip);
        assert(tracker.Observe(3, 0, at(10000), 221) == Decision::Block);
    }
    {
        // Off screen (or the app in the background) for a while: the wait
        // starts again, even if the frame counter stood still.
        PendingTracker tracker;
        assert(tracker.Observe(7, 0, at(0), 1) == Decision::Skip);
        assert(tracker.Observe(7, 0, at(7000), 400) == Decision::Skip);  // restarted here
        assert(tracker.Observe(7, 0, at(9000), 401) == Decision::Skip);
        assert(tracker.Observe(7, 0, at(14990), 402) == Decision::Skip);
        assert(tracker.Observe(7, 0, at(15000), 403) == Decision::Block);
        PendingTracker paused;
        assert(paused.Observe(7, 0, at(0), 1) == Decision::Skip);
        assert(paused.Observe(7, 0, at(60000), 2) == Decision::Skip);
    }
    {
        // A pipeline inherits the time its program was already pending, so a
        // program and then its pipeline share one deadline.
        PendingTracker tracker;
        const uint64_t program = 100, pipeline = 200;
        long long ms = 0;
        uint64_t frame = 0;
        for (; ms < 5000; ms += 20) assert(tracker.Observe(program, 0, at(ms), ++frame) == Decision::Skip);
        for (; ms < 8000; ms += 20) assert(tracker.Observe(pipeline, program, at(ms), ++frame) == Decision::Skip);
        assert(tracker.Observe(pipeline, program, at(ms), ++frame) == Decision::Block);
        // A second pipeline of that program, first seen long after: its own time.
        assert(tracker.Observe(300, program, at(ms + 30000), frame + 2000) == Decision::Skip);
    }
    {
        // Bounded: many keys never grow the table without limit.
        PendingTracker tracker;
        for (uint64_t key = 1; key <= 5000; ++key)
            assert(tracker.Observe(key, 0, at(static_cast<long long>(key) * 10), key) == Decision::Skip);
        assert(tracker.Size() <= 512U);
        tracker.Clear();
        assert(tracker.Size() == 0U);
    }
    return 0;
}
