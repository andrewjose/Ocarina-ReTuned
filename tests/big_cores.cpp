// Cluster selection for the optional thread placement, and one keeper pass on Linux.
#define RETUNED_BIG_CORES_LINUX_TEST 1
#include "../tools/native/android/big_cores.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>

namespace {
int failures = 0;
void Check(bool ok, const char* what) {
    if (!ok) { ++failures; std::printf("FAIL: %s\n", what); }
}
using Cpus = std::vector<std::pair<int, unsigned long>>;

void Selection() {
    using RetunedBigCores::SelectFastCpus;
    // Snapdragon 865: 4 x 1.80 GHz, 3 x 2.42 GHz, 1 x 2.84 GHz.
    Check(SelectFastCpus(Cpus{{0, 1804800}, {1, 1804800}, {2, 1804800}, {3, 1804800}, {4, 2419200},
                              {5, 2419200}, {6, 2419200}, {7, 2841600}}) == 0xf0, "4+3+1 keeps the middle and prime cores");
    // Two clusters, listed out of order.
    Check(SelectFastCpus(Cpus{{7, 2400000}, {0, 1800000}, {6, 2400000}, {1, 1800000}, {5, 2400000},
                              {2, 1800000}, {4, 2400000}, {3, 1800000}}) == 0xf0, "4+4 out of order");
    // Fast cores numbered first.
    Check(SelectFastCpus(Cpus{{0, 3000000}, {1, 3000000}, {2, 2000000}, {3, 2000000}}) == 0x3, "fast cores first");
    Check(SelectFastCpus(Cpus{{0, 2000000}, {1, 2000000}, {2, 2000000}, {3, 2000000}}) == 0, "uniform CPUs: leave alone");
    Check(SelectFastCpus(Cpus{}) == 0, "no information: leave alone");
    Check(SelectFastCpus(Cpus{{0, 1800000}, {1, 1800000}, {2, 1800000}, {3, 2800000}}) == 0, "a single fast core is not enough");
    // 6 + 2 still gives both threads a fast core each.
    Check(SelectFastCpus(Cpus{{0, 1}, {1, 1}, {2, 1}, {3, 1}, {4, 1}, {5, 1}, {6, 2}, {7, 2}}) == 0xc0, "6+2");
    // An offline or unreadable CPU (missing or zero) is neither the slowest nor selected.
    Check(SelectFastCpus(Cpus{{0, 0}, {1, 1800000}, {4, 2400000}, {5, 2400000}}) == 0x30, "zero frequency ignored");
    Check(SelectFastCpus(Cpus{{0, 1800000}, {4, 2400000}, {4, 2400000}}) == 0, "duplicates are counted once");
    Check(SelectFastCpus(Cpus{{0, 1800000}, {64, 2400000}, {70, 2400000}, {-1, 2400000}}) == 0, "CPUs outside the mask are ignored");
    Check(SelectFastCpus(Cpus{{0, 1800000}, {62, 2400000}, {63, 2400000}}) == (std::uint64_t{3} << 62), "highest bits");
}

// A registered thread is put back on the fast CPUs, a thread it created is returned to the
// original mask and nice value, and an unrelated thread is not touched.
void KeeperPass() {
    using namespace RetunedBigCores::Detail;
    std::uint64_t original = 0;
    if (!ReadMask(0, original) || Count(original) < 3) { std::printf("SKIP: keeper pass needs three CPUs\n"); return; }
    std::uint64_t fast = 0, other = 0;
    for (int cpu = 0, taken = 0; cpu < 64 && taken < 2; ++cpu)
        if ((original >> cpu) & 1U) { fast |= std::uint64_t{1} << cpu; ++taken; }
    for (int cpu = 63; cpu >= 0; --cpu)
        if (((original & ~fast) >> cpu) & 1U) { other = std::uint64_t{1} << cpu; break; }
    State state;
    state.Fast = fast;
    state.Original = original;
    state.Keeper = CurrentId();
    std::atomic<pid_t> parent{0}, child{0}, unrelated{0};
    std::atomic<bool> stop{false};
    auto idle = [&] { while (!stop) std::this_thread::sleep_for(std::chrono::milliseconds(5)); };
    std::thread bystander([&] { WriteMask(0, other); unrelated = CurrentId(); idle(); });
    std::thread registered([&] {
        Thread entry{CurrentId(), 5, 0, false};
        ReadNice(0, entry.OriginalNice);
        WriteMask(0, fast);
        entry.Boosted = setpriority(PRIO_PROCESS, 0, entry.Nice) == 0;
        { std::lock_guard lock(state.Mutex); state.Threads.push_back(entry); }
        std::thread inheritor([&] { child = CurrentId(); idle(); });
        // As Android does when the app changes CPU set.
        WriteMask(0, original);
        parent = CurrentId();
        idle();
        inheritor.join();
    });
    while (parent == 0 || child == 0 || unrelated == 0) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    std::uint64_t mask = 0;
    int nice = 0;
    Check(ReadMask(child, mask) && mask == fast && ReadNice(child, nice) && nice == 5, "a new thread inherits mask and nice");
    Sweep(state);
    Check(ReadMask(parent, mask) && mask == fast, "registered thread is placed again");
    Check(ReadNice(parent, nice) && nice == 5, "registered thread keeps its nice value");
    Check(ReadMask(child, mask) && mask == original, "inheriting thread returns to the original mask");
    // The app only raises priority (-4), so going back is allowed to anyone. This
    // test lowers it instead (5), and undoing that needs a privilege CI lacks.
    bool mayRaise = false;
    std::thread([&] { mayRaise = setpriority(PRIO_PROCESS, 0, 5) == 0 && setpriority(PRIO_PROCESS, 0, 0) == 0; }).join();
    if (mayRaise) Check(ReadNice(child, nice) && nice == 0, "inheriting thread returns to the original nice value");
    Check(ReadMask(unrelated, mask) && mask == other, "unrelated thread is untouched");
    Check(ReadMask(0, mask) && mask == original, "the keeper skips itself");
    stop = true;
    registered.join();
    bystander.join();
    Sweep(state);
    { std::lock_guard lock(state.Mutex); Check(state.Threads.empty(), "ended threads are forgotten"); }
}

void Disabled() {
    // Not requested: one line, no change, no keeper.
    unsetenv("RETUNED_THREADS");
    unsetenv("TRIAEVUM_RENDERER_CACHE_DIR");
    std::uint64_t before = 0, after = 0;
    RetunedBigCores::Detail::ReadMask(0, before);
    RetunedBigCores::PinCurrentThread("test", -4);
    RetunedBigCores::PinCurrentThread("test", -4);
    RetunedBigCores::Detail::ReadMask(0, after);
    auto& state = RetunedBigCores::Detail::Shared();
    Check(before == after && state.Fast == 0 && !state.KeeperStarted && state.Threads.empty(), "off by default");
}
} // namespace

int main() {
    Selection();
    KeeperPass();
    Disabled();
    if (failures == 0) std::printf("PASS\n");
    return failures == 0 ? 0 : 1;
}
