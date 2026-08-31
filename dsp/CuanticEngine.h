// Cuantic EQ — DSP engine (JUCE-free core).
//
// Owns all per-channel DSP state and processes audio in place. The JUCE
// processor fills a CuanticParams once per block via setParameters() and then
// calls process(). All audio-thread methods are noexcept and allocation-free.
//
// Signal chain (per channel, independent state):
//   Input Trim -> HPF -> Low Shelf -> Low-Mid -> Mid -> High-Mid -> High Shelf
//   -> LPF -> [Console] -> Output Trim, with a smooth level-safe Global Bypass.
//
// Coefficients (shared L/R, since both channels use the same EQ settings) are
// recomputed only when the relevant parameters change.

#pragma once

#include "CuanticParameters.h"
#include "SmoothedValue.h"
#include "Biquad.h"

namespace cuantic {

class CuanticEngine {
public:
    static constexpr int kMaxChannels = 2;

    void prepare(double sampleRate, int numChannels) noexcept;
    void reset() noexcept;
    void setParameters(const CuanticParams& p) noexcept;
    void process(float* const* channels, int numChannels, int numSamples) noexcept;

    double getSampleRate() const noexcept { return sampleRate_; }

private:
    static float dbToGain(float db) noexcept;

    // Butterworth section Q for section `k` of an `n`-section cascade.
    static double butterworthQ(int k, int nSections) noexcept;

    void updateCoefficients() noexcept;

    double sampleRate_ = 44100.0;
    int    numChannels_ = 0;
    bool   prepared_ = false;

    CuanticParams params_{};

    SmoothedValue inputTrimGain_;
    SmoothedValue outputTrimGain_;
    SmoothedValue bypassMix_;   // 1 = active (wet), 0 = bypassed (dry)

    // --- Per-channel filter state (all bands, independent L/R state) ---
    struct ChannelStrip {
        Biquad hpf[kMaxFilterSections];
        Biquad lowShelf;
        Biquad lowMid;
        Biquad mid;
        Biquad highMid;
        Biquad highShelf;
        Biquad lpf[kMaxFilterSections];

        void reset() noexcept
        {
            for (auto& b : hpf) b.reset();
            lowShelf.reset(); lowMid.reset(); mid.reset();
            highMid.reset(); highShelf.reset();
            for (auto& b : lpf) b.reset();
        }
    };

    ChannelStrip channels_[kMaxChannels];

    // Active cascade depth (0 == band disabled/pass-through).
    int hpfSections_ = 0;
    int lpfSections_ = 0;

    // Snapshot of the params last used to compute coefficients, for change
    // detection (avoids recomputing every block).
    CuanticParams cached_{};
    bool haveCache_ = false;

    // Apply a coefficient to the given band across all channels.
    void setHpfCoeffs(int section, const BiquadCoeffs& c) noexcept;
    void setLpfCoeffs(int section, const BiquadCoeffs& c) noexcept;
};

} // namespace cuantic
