// TapirSync — cross-process / cross-plugin shared-memory sync bus.
//
// A tiny, dependency-free (standard library + OS APIs only) library that lets
// any number of plugin instances on the same machine share a musical
// scale/key plus a tempo/transport snapshot through a single named
// shared-memory region.
//
// Model: one or more "masters" call publish() periodically; any number of
// "followers" call read(). Writes use last-write-wins. Followers use
// isStale() to detect that no master is currently active and fall back to
// their own local defaults.
//
// The library has NO JUCE dependency. Consumers convert between their own
// (e.g. JUCE) types and the plain-C++ structs below.
//
//   #include "TapirSync/TapirSyncBus.h"
//   using namespace tapirsync;
//
//   // Master (broadcaster), e.g. once per audio block:
//   TapirSyncSnapshot s;
//   s.scaleRootNote = 2;               // D
//   s.scaleType     = ScaleType::Dorian;
//   s.tempoBpm      = 128.0;
//   s.transportPlaying = true;
//   s.ppqPosition   = playhead.ppq;
//   TapirSyncBus::getInstance().publish(s);
//
//   // Follower (reader):
//   auto& bus = TapirSyncBus::getInstance();
//   if (! bus.isStale())            // someone is broadcasting
//   {
//       auto snap = bus.read();
//       useScale(snap.scaleRootNote, snap.scaleType);
//   }
//
#pragma once

#include <cstdint>
#include <atomic>

namespace tapirsync
{

// Musical scale / mode. Values are stable on the wire (stored as int32 in the
// shared region) — only ever append new entries at the end, never reorder.
enum class ScaleType : int32_t
{
    Major = 0,
    NaturalMinor,
    HarmonicMinor,
    MelodicMinor,
    Dorian,
    Phrygian,
    Lydian,
    Mixolydian,
    Locrian,
    MajorPentatonic,
    MinorPentatonic,
    Blues,
    WholeTone,
    Chromatic,
    NumScaleTypes
};

// Plain-old-data snapshot exchanged over the bus. Trivially copyable.
struct TapirSyncSnapshot
{
    bool      masterPresent = false;        // is anyone actively broadcasting right now?
    int32_t   scaleRootNote = 0;            // 0 = C .. 11 = B
    ScaleType scaleType      = ScaleType::Major;
    double    tempoBpm       = 120.0;
    bool      transportPlaying = false;
    double    ppqPosition    = 0.0;
    uint64_t  updateCounter  = 0;           // increments on every publish (change detection)
    double    lastUpdateMsSinceEpoch = 0.0; // wall-clock of last publish (staleness detection)
};

// The fixed, well-known shared-memory names. Consumers can reference these to
// document/verify the bus they are attaching to; they are used internally and
// never need to be passed anywhere.
//
//   Windows : CreateFileMappingA / OpenFileMappingA
//   POSIX   : shm_open (leading '/' is required by POSIX)
constexpr const char* kSharedMemoryNameWindows = "TapirWangWangAudio_SyncBus_v1";
constexpr const char* kSharedMemoryNamePosix   = "/tapir_wangwang_syncbus_v1";

// Process-wide singleton wrapping one shared-memory mapping. The mapping is
// created/opened lazily on first getInstance() and kept alive for the process
// lifetime. Only the small, lock-protected read/write of the POD payload
// happens per call — safe to call publish()/read() from the audio thread.
class TapirSyncBus
{
public:
    static TapirSyncBus& getInstance();

    // Master role. Non-blocking: if the cross-process lock can't be taken
    // within a short bounded spin, the publish is skipped rather than stalling
    // the audio thread. No heap allocation, no OS calls beyond the already
    // mapped memory.
    void publish(const TapirSyncSnapshot& snapshot) noexcept;

    // Follower role. Non-blocking read. On lock contention (or if the mapping
    // is unavailable) returns the last successfully read snapshot with
    // masterPresent reflecting staleness.
    TapirSyncSnapshot read() const noexcept;

    // True when no master has published within staleThresholdMs. Also true if
    // the shared memory could not be mapped at all.
    bool isStale(double staleThresholdMs = 2000.0) const noexcept;

    // True if the shared-memory region was successfully mapped. When false the
    // bus degrades to a harmless no-op (publish does nothing, read returns
    // defaults, isStale returns true) so consumers keep working standalone.
    bool isConnected() const noexcept { return region != nullptr; }

    TapirSyncBus(const TapirSyncBus&) = delete;
    TapirSyncBus& operator=(const TapirSyncBus&) = delete;

private:
    TapirSyncBus();
    ~TapirSyncBus();

    struct SharedRegion;   // defined in the .cpp; lives in shared memory

    void*         mappingHandle = nullptr; // OS handle (HANDLE on Win, fd on POSIX-as-int)
    SharedRegion* region        = nullptr; // mapped view, or null if unavailable

    // Process-local cache of the last good read so a contended/failed read
    // still returns a sensible value without allocating.
    mutable TapirSyncSnapshot lastGood {};
};

// Wall-clock milliseconds since the Unix epoch. Exposed because masters that
// build their own snapshot generally don't need to set lastUpdateMsSinceEpoch
// (publish() stamps it), but it's handy for tests and diagnostics.
double nowMsSinceEpoch() noexcept;

} // namespace tapirsync
