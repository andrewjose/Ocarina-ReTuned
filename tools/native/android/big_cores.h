// SPDX-License-Identifier: GPL-2.0-or-later
// Optional: keep the game and render threads on the faster CPU clusters.
//
// Off unless an empty file retuned_threads.on exists in the renderer cache
// directory (TRIAEVUM_RENDERER_CACHE_DIR) or RETUNED_THREADS=1 is set.
//
// Linux gives a new thread its creator's CPU mask and nice value, and Android
// rewrites a thread's mask whenever the app moves between its foreground and
// background CPU sets. One low-priority keeper thread handles both: every two
// seconds it puts the registered threads back on the fast CPUs and returns
// any thread that merely inherited their settings to the original ones.
#pragma once

#include <cstdint>
#include <utility>
#include <vector>

namespace RetunedBigCores {

// Pure selection: every CPU whose top frequency is above the slowest
// cluster's. Returns 0 (leave the scheduler alone) when the CPUs are uniform,
// unknown, or fewer than two would remain.
inline std::uint64_t SelectFastCpus(const std::vector<std::pair<int, unsigned long>>& maximumKhzByCpu) {
    unsigned long slowest = 0;
    for (const auto& [cpu, khz] : maximumKhzByCpu)
        if (cpu >= 0 && cpu < 64 && khz != 0 && (slowest == 0 || khz < slowest)) slowest = khz;
    if (slowest == 0) return 0;
    std::uint64_t mask = 0;
    int count = 0;
    for (const auto& [cpu, khz] : maximumKhzByCpu)
        if (cpu >= 0 && cpu < 64 && khz > slowest && (mask & (std::uint64_t{1} << cpu)) == 0) {
            mask |= std::uint64_t{1} << cpu;
            ++count;
        }
    return count >= 2 ? mask : 0;
}

} // namespace RetunedBigCores

#if defined(__ANDROID__) || defined(RETUNED_BIG_CORES_LINUX_TEST)

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

#include <dirent.h>
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace RetunedBigCores {
namespace Detail {

struct Thread {
    pid_t Id;
    int Nice;          // wanted nice value
    int OriginalNice;  // value before the change, restored on inheritors
    bool Boosted;
};

struct State {
    std::mutex Mutex;
    bool Decided = false;
    bool ReportedOff = false;
    std::uint64_t Fast = 0;
    std::uint64_t Original = 0;
    std::vector<Thread> Threads;
    bool KeeperStarted = false;
    pid_t Keeper = 0;
};

inline State& Shared() {
    static State* state = new State;  // never destroyed: the keeper outlives static teardown
    return *state;
}

inline pid_t CurrentId() { return static_cast<pid_t>(syscall(SYS_gettid)); }

inline cpu_set_t ToSet(std::uint64_t mask) {
    cpu_set_t set;
    CPU_ZERO(&set);
    for (int cpu = 0; cpu < 64; ++cpu)
        if ((mask >> cpu) & 1U) CPU_SET(cpu, &set);
    return set;
}

inline bool ReadMask(pid_t thread, std::uint64_t& mask) {
    cpu_set_t set;
    CPU_ZERO(&set);
    if (sched_getaffinity(thread, sizeof(set), &set) != 0) return false;
    mask = 0;
    for (int cpu = 0; cpu < 64; ++cpu)
        if (CPU_ISSET(cpu, &set)) mask |= std::uint64_t{1} << cpu;
    return true;
}

inline bool WriteMask(pid_t thread, std::uint64_t mask) {
    const cpu_set_t set = ToSet(mask);
    return sched_setaffinity(thread, sizeof(set), &set) == 0;
}

inline bool ReadNice(pid_t thread, int& value) {
    errno = 0;
    const int result = getpriority(PRIO_PROCESS, static_cast<id_t>(thread));
    if (result == -1 && errno != 0) return false;
    value = result;
    return true;
}

inline bool Requested() {
    if (const char* value = std::getenv("RETUNED_THREADS"); value != nullptr && std::strcmp(value, "1") == 0)
        return true;
    const char* directory = std::getenv("TRIAEVUM_RENDERER_CACHE_DIR");
    if (directory == nullptr || *directory == '\0') return false;
    struct stat info {};
    return stat((std::string(directory) + "/retuned_threads.on").c_str(), &info) == 0 && S_ISREG(info.st_mode);
}

inline std::vector<std::pair<int, unsigned long>> ReadMaximumFrequencies() {
    std::vector<std::pair<int, unsigned long>> result;
    for (int cpu = 0; cpu < 64; ++cpu) {
        char path[96];
        std::snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", cpu);
        std::FILE* file = std::fopen(path, "re");
        if (file == nullptr) continue;
        unsigned long khz = 0;
        if (std::fscanf(file, "%lu", &khz) == 1 && khz != 0) result.emplace_back(cpu, khz);
        std::fclose(file);
    }
    return result;
}

inline int Count(std::uint64_t mask) {
    int count = 0;
    for (; mask != 0; mask &= mask - 1) ++count;
    return count;
}

// One pass of the keeper. Separate from the loop so it can be tested.
inline void Sweep(State& state) {
    std::vector<Thread> threads;
    std::uint64_t fast = 0, original = 0;
    pid_t keeper = 0;
    {
        std::lock_guard lock(state.Mutex);
        threads = state.Threads;
        fast = state.Fast;
        original = state.Original;
        keeper = state.Keeper;
    }
    if (fast == 0) return;
    std::vector<pid_t> alive;
    DIR* directory = opendir("/proc/self/task");
    if (directory == nullptr) return;
    while (const dirent* entry = readdir(directory)) {
        char* end = nullptr;
        const long id = std::strtol(entry->d_name, &end, 10);
        if (end == entry->d_name || *end != '\0' || id <= 0) continue;
        const pid_t thread = static_cast<pid_t>(id);
        if (thread == keeper) continue;
        const Thread* registered = nullptr;
        for (const Thread& candidate : threads)
            if (candidate.Id == thread) registered = &candidate;
        std::uint64_t mask = 0;
        if (!ReadMask(thread, mask)) continue;
        int nice = 0;
        const bool niceKnown = ReadNice(thread, nice);
        if (registered != nullptr) {
            alive.push_back(thread);
            // Fails while Android keeps the app on its background CPUs; retried on the next pass.
            if (mask != fast) WriteMask(thread, fast);
            if (registered->Boosted && niceKnown && nice != registered->Nice)
                setpriority(PRIO_PROCESS, static_cast<id_t>(thread), registered->Nice);
            continue;
        }
        // Exactly the fast mask on an unregistered thread means it was created by a registered one.
        if (mask != fast) continue;
        WriteMask(thread, original);
        for (const Thread& parent : threads)
            if (parent.Boosted && niceKnown && nice == parent.Nice && nice != parent.OriginalNice) {
                setpriority(PRIO_PROCESS, static_cast<id_t>(thread), parent.OriginalNice);
                break;
            }
    }
    closedir(directory);
    std::lock_guard lock(state.Mutex);
    std::erase_if(state.Threads, [&](const Thread& thread) {
        for (const pid_t id : alive)
            if (id == thread.Id) return false;
        // Registered after this pass listed the threads: keep it for the next pass.
        for (const Thread& seen : threads)
            if (seen.Id == thread.Id) return true;
        return false;
    });
}

inline void KeeperMain() {
    State& state = Shared();
    std::uint64_t original = 0;
    {
        std::lock_guard lock(state.Mutex);
        state.Keeper = CurrentId();
        original = state.Original;
    }
    // This thread inherited its creator's settings too.
    WriteMask(0, original);
    setpriority(PRIO_PROCESS, 0, 10);
    pthread_setname_np(pthread_self(), "retuned-threads");
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    for (;;) {
        Sweep(state);
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }
}

} // namespace Detail

// Call from the thread to place. nice 0 leaves its priority alone. Safe to
// call again from the same or a replacement thread; does nothing when off.
inline void PinCurrentThread(const char* role, int nice) {
    using namespace Detail;
    State& state = Shared();
    std::unique_lock lock(state.Mutex);
    const pid_t self = CurrentId();
    if (!state.Decided) {
        state.Decided = true;
        if (Requested()) {
            ReadMask(0, state.Original);
            // Only CPUs this process may use at all.
            state.Fast = SelectFastCpus(ReadMaximumFrequencies()) & state.Original;
            // Nothing to gain, and inherited masks could not be told apart, when these are equal.
            if (Count(state.Fast) < 2 || state.Fast == state.Original) state.Fast = 0;
        }
        if (state.Fast == 0) {
            std::fprintf(stderr, "RETUNED_THREADS state=off big=0 mask=0x0 nice=0 result=%s\n",
                         Requested() ? "no_faster_cpus" : "not_requested");
            return;
        }
    }
    if (state.Fast == 0) return;
    for (const Thread& thread : state.Threads)
        if (thread.Id == self) return;
    Thread entry{self, nice, 0, false};
    ReadNice(0, entry.OriginalNice);
    const bool placed = WriteMask(0, state.Fast);
    const int placeError = errno;
    int niceError = 0;
    if (nice != 0 && nice != entry.OriginalNice) {
        if (setpriority(PRIO_PROCESS, 0, nice) == 0) entry.Boosted = true;
        else niceError = errno;
    }
    state.Threads.push_back(entry);
    std::fprintf(stderr, "RETUNED_THREADS state=on role=%s big=%d mask=0x%llx nice=%d result=%s",
                 role, Count(state.Fast), static_cast<unsigned long long>(state.Fast),
                 entry.Boosted ? nice : entry.OriginalNice, placed && niceError == 0 ? "ok" : "partial");
    if (!placed) std::fprintf(stderr, " affinity_errno=%d", placeError);
    if (niceError != 0) std::fprintf(stderr, " nice_errno=%d", niceError);
    std::fputc('\n', stderr);
    if (!state.KeeperStarted) {
        state.KeeperStarted = true;
        lock.unlock();
        try {
            std::thread(KeeperMain).detach();
        } catch (...) {
            std::fprintf(stderr, "RETUNED_THREADS state=on role=keeper result=not_started\n");
        }
    }
}

} // namespace RetunedBigCores

#endif
