#include "TapirSyncBus.h"

#include <chrono>
#include <cstring>

#if defined(_WIN32)
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#else
  #include <sys/mman.h>
  #include <sys/stat.h>
  #include <fcntl.h>
  #include <unistd.h>
#endif

namespace tapirsync
{

// ---------------------------------------------------------------------------
// Shared region layout. This struct lives *in shared memory*, so it must be a
// fixed-size POD with no pointers and no vtable. Zero-initialised shared memory
// (guaranteed by both ftruncate on POSIX and CreateFileMapping on Windows for a
// freshly created mapping) is a valid empty bus: lock == 0 (unlocked),
// updateCounter == 0 (no master yet).
//
// std::atomic<uint32_t> is used across processes; it is lock-free and
// address-free on all target platforms, so operating on it in place over the
// zero-filled mapping (without running a constructor) is safe here.
// ---------------------------------------------------------------------------
struct TapirSyncBus::SharedRegion
{
    std::atomic<uint32_t> lock;      // 0 = free, 1 = held (cross-process spinlock)
    uint32_t              magic;     // set once initialised, for sanity only

    // Payload (mirrors TapirSyncSnapshot, minus the derived masterPresent):
    int32_t   scaleRootNote;
    int32_t   scaleType;
    double    tempoBpm;
    uint32_t  transportPlaying;
    double    ppqPosition;
    uint64_t  updateCounter;
    double    lastUpdateMsSinceEpoch;
};

static constexpr uint32_t kMagic   = 0x54505253u; // 'TPRS'
static constexpr int      kMaxSpin = 4000;        // bounded: ~a few microseconds

double nowMsSinceEpoch() noexcept
{
    using namespace std::chrono;
    return (double) duration_cast<microseconds>(
               system_clock::now().time_since_epoch()).count() / 1000.0;
}

// RAII bounded spinlock over the cross-process atomic. Never blocks: if the
// lock can't be taken within kMaxSpin attempts, ownership is not acquired and
// the caller skips its read/write cycle.
namespace
{
    class ScopedTryLock
    {
    public:
        explicit ScopedTryLock(std::atomic<uint32_t>& l) noexcept : lock(&l)
        {
            for (int i = 0; i < kMaxSpin; ++i)
            {
                uint32_t expected = 0;
                if (lock->compare_exchange_weak(expected, 1u,
                                                std::memory_order_acquire,
                                                std::memory_order_relaxed))
                {
                    held = true;
                    return;
                }
              #if defined(_WIN32)
                YieldProcessor();
              #elif defined(__i386__) || defined(__x86_64__)
                __builtin_ia32_pause();
              #endif
            }
        }

        ~ScopedTryLock() noexcept
        {
            if (held)
                lock->store(0u, std::memory_order_release);
        }

        bool owns() const noexcept { return held; }

    private:
        std::atomic<uint32_t>* lock = nullptr;
        bool held = false;
    };
} // namespace

// ---------------------------------------------------------------------------
// Construction: map (creating if necessary) the shared region once.
// ---------------------------------------------------------------------------
TapirSyncBus::TapirSyncBus()
{
#if defined(_WIN32)
    HANDLE h = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                  0, (DWORD) sizeof(SharedRegion), kSharedMemoryNameWindows);
    if (h != nullptr)
    {
        void* view = MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedRegion));
        if (view != nullptr)
        {
            mappingHandle = h;
            region = reinterpret_cast<SharedRegion*>(view);
        }
        else
        {
            CloseHandle(h);
        }
    }
#else
    int fd = shm_open(kSharedMemoryNamePosix, O_CREAT | O_RDWR, 0666);
    if (fd >= 0)
    {
        // ftruncate is idempotent; a freshly created object is zero-filled.
        if (ftruncate(fd, (off_t) sizeof(SharedRegion)) == 0)
        {
            void* view = mmap(nullptr, sizeof(SharedRegion), PROT_READ | PROT_WRITE,
                              MAP_SHARED, fd, 0);
            if (view != MAP_FAILED)
            {
                mappingHandle = reinterpret_cast<void*>((intptr_t) fd);
                region = reinterpret_cast<SharedRegion*>(view);
            }
            else
            {
                ::close(fd);
            }
        }
        else
        {
            ::close(fd);
        }
    }
#endif

    // Best-effort one-time init of the magic under the lock. Zero-fill already
    // gives us a valid unlocked/empty state, so failing to take the lock here
    // is harmless.
    if (region != nullptr)
    {
        ScopedTryLock guard(region->lock);
        if (guard.owns() && region->magic != kMagic)
        {
            region->magic = kMagic;
            // Leave counters/payload at their zero defaults.
        }
    }
}

TapirSyncBus::~TapirSyncBus()
{
    if (region != nullptr)
    {
#if defined(_WIN32)
        UnmapViewOfFile(region);
        if (mappingHandle != nullptr)
            CloseHandle((HANDLE) mappingHandle);
#else
        munmap(region, sizeof(SharedRegion));
        ::close((int) (intptr_t) mappingHandle);
        // Intentionally do NOT shm_unlink: other processes may still need it.
#endif
    }
    region = nullptr;
    mappingHandle = nullptr;
}

TapirSyncBus& TapirSyncBus::getInstance()
{
    static TapirSyncBus instance;
    return instance;
}

// ---------------------------------------------------------------------------
void TapirSyncBus::publish(const TapirSyncSnapshot& s) noexcept
{
    if (region == nullptr)
        return;

    ScopedTryLock guard(region->lock);
    if (! guard.owns())
        return;                       // skip rather than block the audio thread

    region->scaleRootNote        = s.scaleRootNote;
    region->scaleType            = (int32_t) s.scaleType;
    region->tempoBpm             = s.tempoBpm;
    region->transportPlaying     = s.transportPlaying ? 1u : 0u;
    region->ppqPosition          = s.ppqPosition;
    region->updateCounter        = region->updateCounter + 1u;
    region->lastUpdateMsSinceEpoch = nowMsSinceEpoch();
    region->magic                = kMagic;
}

TapirSyncSnapshot TapirSyncBus::read() const noexcept
{
    if (region == nullptr)
        return lastGood;              // defaults; masterPresent stays false

    ScopedTryLock guard(region->lock);
    if (! guard.owns())
        return lastGood;              // contended: return last good value

    TapirSyncSnapshot out;
    out.scaleRootNote        = region->scaleRootNote;
    out.scaleType            = (ScaleType) region->scaleType;
    out.tempoBpm             = region->tempoBpm;
    out.transportPlaying     = region->transportPlaying != 0u;
    out.ppqPosition          = region->ppqPosition;
    out.updateCounter        = region->updateCounter;
    out.lastUpdateMsSinceEpoch = region->lastUpdateMsSinceEpoch;

    const bool everPublished = (region->magic == kMagic) && (out.updateCounter > 0);
    const double age = nowMsSinceEpoch() - out.lastUpdateMsSinceEpoch;
    out.masterPresent = everPublished && (age <= 2000.0);

    lastGood = out;
    return out;
}

bool TapirSyncBus::isStale(double staleThresholdMs) const noexcept
{
    if (region == nullptr)
        return true;

    double lastUpdate = 0.0;
    uint64_t counter = 0;
    uint32_t magic = 0;
    {
        ScopedTryLock guard(region->lock);
        if (! guard.owns())
        {
            // Fall back to the cached snapshot's timestamp.
            lastUpdate = lastGood.lastUpdateMsSinceEpoch;
            counter    = lastGood.updateCounter;
            magic      = kMagic;
        }
        else
        {
            lastUpdate = region->lastUpdateMsSinceEpoch;
            counter    = region->updateCounter;
            magic      = region->magic;
        }
    }

    if (magic != kMagic || counter == 0)
        return true;
    return (nowMsSinceEpoch() - lastUpdate) > staleThresholdMs;
}

} // namespace tapirsync
