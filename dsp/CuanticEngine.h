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
// Click-free automation (Phase 4):
//   * Continuous parameters (band freq/gain/Q, shelf slope, HPF/LPF freq) are
//     smoothed and coefficients are recomputed at control-block rate from the
//     smoothed values — always a valid, stable filter (no coefficient-domain
//     interpolation instability).
//   * Discrete HPF/LPF slope (section-count) changes crossfade between an old
//     and a new filter bank over a short time, so switching order never clicks.

#pragma once

#include "CuanticParameters.h"
#include "SmoothedValue.h"
#include "Biquad.h"

#include <atomic>

namespace cuantic {

class CuanticEngine {
public:
    static constexpr int kMaxChannels = 2;

    // Samples between coefficient recomputes while smoothing (control rate).
    static constexpr int kControlBlock = 16;

    void prepare(double sampleRate, int numChannels) noexcept;
    void reset() noexcept;
    void setParameters(const CuanticParams& p) noexcept;
    void process(float* const* channels, int numChannels, int numSamples) noexcept;

    double getSampleRate() const noexcept { return sampleRate_; }

    // Current dynamic-band gain reduction in dB (<= 0), for UI metering.
    // Realtime-safe: written by the audio thread, read by the UI thread.
    float getDynamicReductionDb() const noexcept
    {
        return uiReductionDb_.load(std::memory_order_relaxed);
    }

private:
    static float  dbToGain(float db) noexcept;
    static double butterworthQ(int k, int nSections) noexcept;

    // Smoothed (per-control-block) continuous parameter values.
    struct SmoothParams {
        float hpfFreq = 0, lpfFreq = 0;
        float lowShelfFreq = 0, lowShelfGain = 0, lowShelfSlope = 0;
        float lowMidFreq = 0, lowMidGain = 0, lowMidQ = 0;
        float midFreq = 0, midGain = 0, midQ = 0;
        float highMidFreq = 0, highMidGain = 0, highMidQ = 0;
        float highShelfFreq = 0, highShelfGain = 0, highShelfSlope = 0;
        float amount = 1.0f;        // 0..1 macro factor
        float consoleDrive = 0.0f;  // 0..1, gated by consoleEnabled
    };

    void snapSmoothToTarget() noexcept;          // jump smoothed = target
    bool advanceSmooth() noexcept;               // one control-block step; true if still moving
    void recomputeBandCoeffs() noexcept;         // from smoothed_ onto both channels
    void designHighMid() noexcept;               // high-mid bell w/ dynamic reduction
    void updateDynamicReduction() noexcept;      // envelope -> reduction (per control block)
    void updateDetectorTimes() noexcept;         // attack/release coeffs from ms
    void startSlopeTransitionsIfNeeded(const CuanticParams& prev) noexcept;

    double sampleRate_ = 44100.0;
    int    numChannels_ = 0;
    bool   prepared_ = false;

    CuanticParams params_{};   // latest targets
    SmoothParams  smoothed_{}; // current smoothed continuous values
    bool   smoothing_ = false;
    float  smoothAlpha_ = 1.0f; // per-control-block one-pole coefficient

    SmoothedValue inputTrimGain_;
    SmoothedValue outputTrimGain_;
    SmoothedValue bypassMix_;   // 1 = active (wet), 0 = bypassed (dry)

    // --- Per-channel filter state ---
    // HPF/LPF use two banks (A/B) to crossfade discrete slope changes.
    struct ChannelStrip {
        Biquad hpf[2][kMaxFilterSections];
        Biquad lpf[2][kMaxFilterSections];
        Biquad lowShelf, lowMid, mid, highMid, highShelf;
        Biquad hmDetect;   // band-limited detector filter for the dynamic band

        void resetAll() noexcept
        {
            for (auto& bank : hpf) for (auto& b : bank) b.reset();
            for (auto& bank : lpf) for (auto& b : bank) b.reset();
            lowShelf.reset(); lowMid.reset(); mid.reset();
            highMid.reset(); highShelf.reset(); hmDetect.reset();
        }
    };
    ChannelStrip channels_[kMaxChannels];

    // --- Console saturation (per block, gain-compensated tanh) ---
    bool  consoleOn_  = false;
    float consoleDriveEff_ = 0.0f; // effective drive this block (drive * amount)
    float consoleG_   = 1.0f;      // pre-gain

    // --- Dynamic band (High-Mid downward) ---
    float detState_    = 0.0f;   // envelope state (|x| for Peak, x^2 for RMS)
    float attackCoef_  = 0.0f;
    float releaseCoef_ = 0.0f;
    float dynReductionDb_ = 0.0f;             // current reduction applied to bell
    std::atomic<float> uiReductionDb_ { 0.0f }; // published copy for the UI

    // HPF/LPF bank management. `Cur` is the primary bank; during a transition
    // `Inc` (the other bank) fades in over xfadeCountdown samples.
    struct CascadeState {
        int  curBank   = 0;
        int  curSections = 0;   // sections in the primary bank
        int  incSections = 0;   // sections in the incoming bank
        int  xfadeCountdown = 0;
        int  xfadeTotal = 0;
    };
    CascadeState hpfState_;
    CascadeState lpfState_;

    // Set coefficients for a whole cascade bank across all channels.
    void designHpfBank(int bank, int sections, float freq) noexcept;
    void designLpfBank(int bank, int sections, float freq) noexcept;
};

} // namespace cuantic
