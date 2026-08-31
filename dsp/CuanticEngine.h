// Cuantic EQ — DSP engine (JUCE-free core).
//
// Owns all per-channel DSP state and processes audio in place. The JUCE
// processor fills a CuanticParams once per block via setParameters() and then
// calls process(). All audio-thread methods are noexcept and allocation-free.
//
// Phase 1 scope: Input Trim, Output Trim and a smooth, level-safe Global Bypass.
// The EQ chain is currently an identity pass-through (transparent). Later phases
// add the filter chain, dynamic band and console between the trims.

#pragma once

#include "CuanticParameters.h"
#include "SmoothedValue.h"
#include "Biquad.h"

namespace cuantic {

class CuanticEngine {
public:
    static constexpr int kMaxChannels = 2;

    // Allocate/prepare for a given sample rate and channel count. NOT
    // realtime-safe — call from prepareToPlay, never from process().
    void prepare(double sampleRate, int numChannels) noexcept;

    // Reset all smoothing/filter state without reallocating.
    void reset() noexcept;

    // Push new target parameter values (call once per block, before process).
    void setParameters(const CuanticParams& p) noexcept;

    // Process `numChannels` de-interleaved buffers of `numSamples` in place.
    void process(float* const* channels, int numChannels, int numSamples) noexcept;

    double getSampleRate() const noexcept { return sampleRate_; }

private:
    static float dbToGain(float db) noexcept;

    // Recompute filter coefficients from params_ when the relevant values have
    // changed since the last update. Bounded math, no allocation — RT-safe.
    void updateCoefficients() noexcept;

    double sampleRate_ = 44100.0;
    int    numChannels_ = 0;
    bool   prepared_ = false;

    CuanticParams params_{};

    SmoothedValue inputTrimGain_;
    SmoothedValue outputTrimGain_;
    SmoothedValue bypassMix_;   // 1 = active (wet), 0 = bypassed (dry)

    // --- Static EQ bands (one Biquad per channel per band) ---
    Biquad midBell_[kMaxChannels];

    // Cached params used to detect when coefficients must be recomputed.
    float cachedMidFreq_ = -1.0f, cachedMidGain_ = -1.0f, cachedMidQ_ = -1.0f;
};

} // namespace cuantic
