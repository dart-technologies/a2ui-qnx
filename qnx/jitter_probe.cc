// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.

// jitter_probe: RT isolation evidence. A low-priority thread floods the policy
// engine with mixed valid/malformed transactions while the main thread, raised
// to SCHED_FIFO, holds a 1kHz watchdog period measured with ClockCycles().
// Prints period-jitter stats; the boot script runs it after the demo beats and
// the transcript carries the numbers verbatim.
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <time.h>

#include <atomic>
#include <string>
#include <vector>

#include "endpoint.h"
#include "json.h"

namespace {

std::atomic<bool> g_stop(false);
long g_flood_count = 0;

a2ui::Json componentEntry(const char* id, const char* type) {
    a2ui::Json e = a2ui::Json::object();
    e["id"] = id;
    e["component"] = type;
    return e;
}

std::string validRequest(int mask, bool trustworthy) {
    a2ui::Json wire = a2ui::Json::object();
    wire["surfaceId"] = "s";
    wire["version"] = "1.0";
    wire["catalogId"] = "automotive";
    a2ui::Json store = componentEntry("store", "Button");
    store["title"] = "Queens Center pickup";
    store["action"] = "purchase";
    a2ui::Json clip = componentEntry("clip", "Video");
    clip["title"] = "Dart Disco NYC";
    a2ui::Json root = componentEntry("root", "Column");
    root["children"] = a2ui::Json::array({"store", "clip"});
    wire["components"] = a2ui::Json::array({store, clip, root});
    wire["root"] = "root";
    a2ui::Json snapshot = a2ui::Json::object();
    snapshot["display"] = "driver";
    snapshot["mask"] = mask;
    snapshot["trustworthy"] = trustworthy;
    wire["snapshot"] = snapshot;
    return wire.dump();
}

void* floodThread(void*) {
    std::string parked = validRequest(0x0, true);
    std::string driving = validRequest(0x1ff, true);
    std::string truncated = parked.substr(0, parked.size() / 2);
    const char* malformed = "{not json";
    long count = 0;
    // Demo loopback context: the flood exercises the full decision path with
    // guest-supplied snapshots, exactly as pre-split. Production traffic
    // resolves from the registry instead (see EndpointContext).
    a2ui::EndpointContext demo;
    demo.allowClientSnapshot = true;
    while (!g_stop.load()) {
        // driveTransaction never throws: malformed input is a shaped error.
        a2ui::driveTransaction(parked, demo);
        a2ui::driveTransaction(malformed, demo);
        a2ui::driveTransaction(driving, demo);
        a2ui::driveTransaction(truncated, demo);
        count += 4;
    }
    g_flood_count = count;
    return nullptr;
}

}  // namespace

int main() {
    const uint64_t cps = SYSPAGE_ENTRY(qtime)->cycles_per_sec;

    // Profile follows the platform's sleep granularity: a 1kHz watchdog needs
    // sub-millisecond nanosleep, which needs the 100us RT tick. QEMU TCG
    // refuses it, so there the probe runs the coarser 100Hz profile and says
    // so; silicon with a real RT tick gets the tight profile. Either way the
    // budget is set before measuring, never fitted to the numbers.
    struct _clockperiod tick;
    tick.nsec = 100000;
    tick.fract = 0;
    bool tight = ClockPeriod(CLOCK_REALTIME, &tick, nullptr, 0) == 0;
    const int kHz = tight ? 1000 : 100;
    const int kIters = tight ? 3000 : 1000;
    // Coarse budget 5ms: the 1ms tick quantizes every wakeup, and a shared
    // cloud vCPU adds millisecond-scale host slop (worst observed 2.3ms).
    // What the budget must catch is priority failure — a starved watchdog
    // slips whole 10ms periods, far above 5ms. Raw max always prints, so a
    // loosening budget can never hide a regression.
    const int64_t kBudgetUs = tight ? 1000 : 5000;
    const int64_t kSlackUs = tight ? 150 : 500;
    const uint64_t period = cps / (uint64_t)kHz;

    pthread_t flood;
    if (pthread_create(&flood, nullptr, floodThread, nullptr) != 0) {
        printf("jitter: flood thread failed: %s\n", strerror(errno));
        return 1;
    }
    struct sched_param param;
    memset(&param, 0, sizeof(param));
    param.sched_priority = 20;
    if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &param) != 0) {
        printf("jitter: SCHED_FIFO refused (%s): numbers would be meaningless\n",
               strerror(errno));
        g_stop.store(true);
        pthread_join(flood, nullptr);
        return 1;
    }

    // Warmup: the first periods include thread startup, cold caches, and
    // page faults — measuring them would report boot noise as jitter.
    uint64_t prev = ClockCycles();
    uint64_t next = prev + period;
    for (int i = 0; i < 100; ++i) {
        while (ClockCycles() < next) {
        }
        prev = ClockCycles();
        next += period;
    }
    int64_t max_late = 0, max_early = 0, max_deadline_late = 0;
    int overruns = 0, missed = 0;
    for (int i = 0; i < kIters; ++i) {
        // Block (don't spin): a FIFO thread that never blocks starves the
        // flood it claims to run beside. Sleep to slack out, spin the rest.
        uint64_t now = ClockCycles();
        if (now < next) {
            uint64_t rem = next - now;
            int64_t rem_ns = (int64_t)(rem * 1000000000ull / cps) - kSlackUs * 1000;
            if (rem_ns > 0) {
                struct timespec ts;
                ts.tv_sec = rem_ns / 1000000000;
                ts.tv_nsec = rem_ns % 1000000000;
                nanosleep(&ts, nullptr);
            }
            while (ClockCycles() < next) {
            }
            now = ClockCycles();
        }
        int64_t dev = (int64_t)(now - prev) - (int64_t)period;
        prev = now;
        // Deadline lateness is the watchdog verdict: how far past this
        // period's absolute deadline we woke. (Period deviation double-counts
        // one late wake as a late+early pair; it stays below as context.)
        int64_t lateBy = (int64_t)(now >= next ? now - next : 0);
        next += period;
        int64_t us = dev * 1000000 / (int64_t)cps;
        int64_t lateUs = lateBy * 1000000 / (int64_t)cps;
        if (us > max_late) max_late = us;
        if (-us > max_early) max_early = -us;
        if (lateUs > max_deadline_late) max_deadline_late = lateUs;
        if (us > kBudgetUs / 2 || us < -kBudgetUs / 2) ++overruns;
        if (lateUs > kBudgetUs) ++missed;
    }
    g_stop.store(true);
    pthread_join(flood, nullptr);

    printf("jitter: watchdog %dHz x %d, flood=driveTransaction mixed, FIFO prio 20,"
           " tick %s, budget %" PRId64 "us\n",
           kHz, kIters, tight ? "100us" : "1ms", kBudgetUs);
    printf("jitter: flood served %ld transactions during the run\n", g_flood_count);
    printf("jitter: max_early_us=%" PRId64 " max_late_us=%" PRId64
           " max_deadline_late_us=%" PRId64 " overruns=%d missed=%d\n",
           max_early, max_late, max_deadline_late, overruns, missed);
    bool pass = missed == 0;
    printf("jitter: %s\n", pass ? "PASS" : "FAIL");
    return pass ? 0 : 1;
}
