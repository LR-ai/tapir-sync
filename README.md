# Tapir Sync

A tiny, dependency-free C++17 **shared-memory sync bus** for "Tapir Wang Wang
Audio" plugins. It lets any number of plugin instances on the same machine
share a **currently selected musical scale/key** plus a **tempo/transport
snapshot** — even across different plugins and across separate DAW/Standalone
*processes*, which the host `AudioPlayHead` cannot do.

This is **not** a replacement for host tempo sync. When plugins live in the
same host project the DAW already shares tempo/transport. Tapir Sync fills the
gap the host does not cover: broadcasting a chosen scale/key (and a transport
snapshot for the no-shared-host / Standalone case) between arbitrary instances.

No JUCE dependency — standard library + OS shared-memory APIs only. The
consuming plugin converts between its own (e.g. JUCE) types and the plain
structs here.

## Master / follower model

- **Master** — an instance that wants to broadcast calls `publish()`
  periodically (e.g. once per audio block or from a UI timer) with a filled-in
  `TapirSyncSnapshot`.
- **Follower** — any instance calls `read()` to get the current bus state, and
  `isStale()` to decide whether a master is actually active. When the bus is
  stale (no master published within the threshold), followers should fall back
  to their own local defaults.
- **Multiple masters** — allowed. Behavior is **last-write-wins**; there is no
  arbitration. If two instances both publish, the most recent `publish()` wins.

Writes and reads are protected by a bounded cross-process spinlock living at the
start of the shared region. If the lock can't be acquired within a few
microseconds the call is **skipped rather than blocked**, so `publish()` /
`read()` are safe to call from the audio thread (no allocation, no OS calls
beyond the already-mapped memory, no unbounded spinning).

## Shared-memory names (fixed constants)

Both are exposed in the header as `tapirsync::kSharedMemoryName*`. All
consumers must use the same names to attach to the same bus:

| Platform | API | Name |
|----------|-----|------|
| Windows  | `CreateFileMappingA` / `MapViewOfFile` | `TapirWangWangAudio_SyncBus_v1` |
| macOS / Linux | `shm_open` / `mmap` | `/tapir_wangwang_syncbus_v1` |

The `_v1` suffix is the on-disk layout version. If the shared struct layout ever
changes incompatibly, bump it (and the `ScaleType` enum only ever *appends*
values so existing indices stay stable).

## API

```cpp
namespace tapirsync {

enum class ScaleType : int32_t {
    Major, NaturalMinor, HarmonicMinor, MelodicMinor, Dorian, Phrygian,
    Lydian, Mixolydian, Locrian, MajorPentatonic, MinorPentatonic, Blues,
    WholeTone, Chromatic, NumScaleTypes
};

struct TapirSyncSnapshot {
    bool      masterPresent = false;         // set by read(): a fresh master exists
    int32_t   scaleRootNote = 0;             // 0=C .. 11=B
    ScaleType scaleType      = ScaleType::Major;
    double    tempoBpm       = 120.0;
    bool      transportPlaying = false;
    double    ppqPosition    = 0.0;
    uint64_t  updateCounter  = 0;            // increments each publish
    double    lastUpdateMsSinceEpoch = 0.0;  // wall-clock of last publish
};

class TapirSyncBus {
public:
    static TapirSyncBus& getInstance();
    void publish(const TapirSyncSnapshot&) noexcept;   // master
    TapirSyncSnapshot read() const noexcept;           // follower
    bool isStale(double staleThresholdMs = 2000.0) const noexcept;
    bool isConnected() const noexcept;                 // false => degrades to no-op
};

}
```

`publish()` stamps `updateCounter` and `lastUpdateMsSinceEpoch` for you — a
master only needs to fill the musical/transport fields. `read()` derives
`masterPresent` from staleness (2 s window).

## Usage example

```cpp
#include "TapirSync/TapirSyncBus.h"
using namespace tapirsync;

// --- Master (e.g. a scale-picker plugin), once per block ---
void MyPlugin::broadcastScale(const juce::AudioPlayHead::PositionInfo& pos)
{
    TapirSyncSnapshot s;
    s.scaleRootNote    = currentRoot;               // 0..11
    s.scaleType        = ScaleType::MinorPentatonic;
    s.tempoBpm         = pos.getBpm().orFallback(120.0);
    s.transportPlaying = pos.getIsPlaying();
    s.ppqPosition      = pos.getPpqPosition().orFallback(0.0);
    TapirSyncBus::getInstance().publish(s);
}

// --- Follower (e.g. Acid Tapir), when deciding which notes to allow ---
void MyPlugin::applyExternalScale()
{
    auto& bus = TapirSyncBus::getInstance();
    if (bus.isStale())            // nobody broadcasting -> use my own setting
        return;

    const auto snap = bus.read();
    quantizeToScale(snap.scaleRootNote, snap.scaleType);
}
```

## Using it from another CMake project (FetchContent)

```cmake
include(FetchContent)
FetchContent_Declare(tapir_sync
    GIT_REPOSITORY https://github.com/LR-ai/tapir-sync.git
    GIT_TAG main)
FetchContent_MakeAvailable(tapir_sync)

target_link_libraries(YourPluginTarget PRIVATE tapir_sync)
```

The self-test/demo only builds when this repo is the top-level project, so it is
not built when you pull it in via FetchContent.

## Building / testing locally

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The self-test acts as both master and follower in one process: it publishes a
known scale/tempo snapshot, reads it back and asserts the values round-trip,
verifies `updateCounter` increments per publish, and checks that `isStale()`
flips true shortly after publishing stops.

## CI

GitHub Actions builds and runs the self-test on **ubuntu-latest**,
**windows-latest** and **macos-latest** on every push to `main`, asserting a
success exit code — proving the cross-platform shared-memory logic works.
