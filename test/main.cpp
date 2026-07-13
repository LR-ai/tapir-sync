// Self-test / demo for TapirSync. Acts as both master and follower in the same
// process: publishes a known scale/tempo snapshot, reads it back, asserts the
// values round-trip, and verifies isStale() flips true after publishing stops.
//
// Exits 0 on success, non-zero on any failed check.

#include "TapirSync/TapirSyncBus.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

using namespace tapirsync;

static int failures = 0;

static void check(bool cond, const char* what)
{
    if (cond)
    {
        std::printf("  ok   : %s\n", what);
    }
    else
    {
        std::printf("  FAIL : %s\n", what);
        ++failures;
    }
}

static bool approx(double a, double b, double eps = 1e-9)
{
    return std::fabs(a - b) <= eps;
}

int main()
{
    std::printf("TapirSync self-test\n");
    std::printf("  shm (windows) : %s\n", kSharedMemoryNameWindows);
    std::printf("  shm (posix)   : %s\n", kSharedMemoryNamePosix);

    auto& bus = TapirSyncBus::getInstance();
    check(bus.isConnected(), "shared memory mapped");

    // A brand-new bus (nobody has published) must report stale.
    check(bus.isStale(), "bus stale before any publish");

    // ---- Master publishes a known snapshot ----
    TapirSyncSnapshot out;
    out.scaleRootNote    = 2;                    // D
    out.scaleType        = ScaleType::Dorian;
    out.tempoBpm         = 128.5;
    out.transportPlaying = true;
    out.ppqPosition      = 17.25;
    bus.publish(out);

    // ---- Follower reads it back ----
    const TapirSyncSnapshot in = bus.read();
    check(in.masterPresent,                      "masterPresent true after publish");
    check(in.scaleRootNote == 2,                 "scaleRootNote round-trips");
    check(in.scaleType == ScaleType::Dorian,     "scaleType round-trips");
    check(approx(in.tempoBpm, 128.5),            "tempoBpm round-trips");
    check(in.transportPlaying,                   "transportPlaying round-trips");
    check(approx(in.ppqPosition, 17.25),         "ppqPosition round-trips");
    check(in.updateCounter >= 1,                 "updateCounter incremented");
    check(! bus.isStale(),                       "not stale immediately after publish");

    // ---- updateCounter monotonically increments on republish ----
    const uint64_t before = bus.read().updateCounter;
    out.tempoBpm = 90.0;
    bus.publish(out);
    const TapirSyncSnapshot in2 = bus.read();
    check(in2.updateCounter == before + 1,       "updateCounter increments per publish");
    check(approx(in2.tempoBpm, 90.0),            "updated tempo reflected");

    // ---- Staleness flips true once the master stops publishing ----
    // Use a short threshold so the test stays fast but exercises the real path.
    const double shortThresholdMs = 250.0;
    check(! bus.isStale(shortThresholdMs),       "fresh publish not stale (250ms window)");
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    check(bus.isStale(shortThresholdMs),         "stale after 600ms with no publish (250ms window)");

    // A fresh publish clears staleness again.
    bus.publish(out);
    check(! bus.isStale(shortThresholdMs),       "publish clears staleness");

    // ---- A degraded read (default snapshot semantics) ----
    check(bus.read().masterPresent,              "masterPresent true while fresh");

    std::printf(failures == 0 ? "\nALL PASSED\n" : "\n%d CHECK(S) FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
