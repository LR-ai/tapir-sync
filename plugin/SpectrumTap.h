// Cuantic EQ — post-EQ spectrum tap.
//
// The audio thread only writes samples into a ring and, once a block is full,
// does a bounded memcpy into a snapshot buffer (NO FFT, no allocation, no locks).
// The UI thread pulls the snapshot and runs the FFT off the audio thread. A torn
// frame is harmless for a visualizer, so a single ready-flag hand-off suffices.

#pragma once

#include <atomic>
#include <cstring>

class SpectrumTap {
public:
    static constexpr int kOrder = 11;          // 2048-point FFT
    static constexpr int kSize  = 1 << kOrder;

    // Audio thread: push one (mono) post-EQ sample.
    inline void pushSample(float s) noexcept
    {
        if (fifoIndex_ >= kSize)
        {
            if (! ready_.load(std::memory_order_relaxed))
            {
                std::memcpy(snapshot_, fifo_, sizeof(float) * kSize);
                ready_.store(true, std::memory_order_release);
            }
            fifoIndex_ = 0;
        }
        fifo_[fifoIndex_++] = s;
    }

    // UI thread: if a fresh block is ready, copy it (zero-padded to 2*kSize for
    // an in-place real FFT) and return true.
    inline bool readInto(float* dst2N) noexcept
    {
        if (! ready_.load(std::memory_order_acquire))
            return false;
        std::memcpy(dst2N, snapshot_, sizeof(float) * kSize);
        std::memset(dst2N + kSize, 0, sizeof(float) * kSize);
        ready_.store(false, std::memory_order_release);
        return true;
    }

private:
    float fifo_[kSize] {};
    int   fifoIndex_ = 0;
    float snapshot_[kSize] {};
    std::atomic<bool> ready_ { false };
};
