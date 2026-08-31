// Cuantic EQ — DSP engine implementation (Phase 1).

#include "CuanticEngine.h"

#include <cmath>

namespace cuantic {

// Smoothing time for continuous gain-type parameters and the bypass crossfade.
// Long enough to avoid zipper noise, short enough to feel responsive.
static constexpr double kSmoothSeconds = 0.02; // 20 ms

float CuanticEngine::dbToGain(float db) noexcept
{
    return std::pow(10.0f, db * 0.05f);
}

void CuanticEngine::prepare(double sampleRate, int numChannels) noexcept
{
    sampleRate_  = sampleRate > 0.0 ? sampleRate : 44100.0;
    numChannels_ = numChannels < kMaxChannels ? numChannels : kMaxChannels;
    if (numChannels_ < 0) numChannels_ = 0;
    prepared_ = true;

    inputTrimGain_.reset(sampleRate_, kSmoothSeconds);
    outputTrimGain_.reset(sampleRate_, kSmoothSeconds);
    bypassMix_.reset(sampleRate_, kSmoothSeconds);

    // Snap smoothers to the current target values so the first block does not
    // ramp from zero.
    inputTrimGain_.setCurrentAndTarget(dbToGain(params_.inputTrimDb));
    outputTrimGain_.setCurrentAndTarget(dbToGain(params_.outputTrimDb));
    bypassMix_.setCurrentAndTarget(params_.globalBypass ? 0.0f : 1.0f);

    for (auto& b : midBell_) b.reset();
    // Force a coefficient (re)compute on the next setParameters/first block.
    cachedMidFreq_ = cachedMidGain_ = cachedMidQ_ = -1.0f;
    updateCoefficients();
}

void CuanticEngine::reset() noexcept
{
    inputTrimGain_.setCurrentAndTarget(dbToGain(params_.inputTrimDb));
    outputTrimGain_.setCurrentAndTarget(dbToGain(params_.outputTrimDb));
    bypassMix_.setCurrentAndTarget(params_.globalBypass ? 0.0f : 1.0f);
    for (auto& b : midBell_) b.reset();
}

void CuanticEngine::updateCoefficients() noexcept
{
    // Mid bell — recompute only when its frequency/gain/Q changed.
    if (params_.midFreqHz != cachedMidFreq_ ||
        params_.midGainDb != cachedMidGain_ ||
        params_.midQ      != cachedMidQ_)
    {
        const BiquadCoeffs c = coeff::bell(params_.midFreqHz, params_.midQ,
                                           params_.midGainDb, sampleRate_);
        for (auto& b : midBell_) b.setCoeffs(c);
        cachedMidFreq_ = params_.midFreqHz;
        cachedMidGain_ = params_.midGainDb;
        cachedMidQ_    = params_.midQ;
    }
}

void CuanticEngine::setParameters(const CuanticParams& p) noexcept
{
    params_ = p;
    inputTrimGain_.setTarget(dbToGain(p.inputTrimDb));
    outputTrimGain_.setTarget(dbToGain(p.outputTrimDb));
    bypassMix_.setTarget(p.globalBypass ? 0.0f : 1.0f);
    updateCoefficients();
}

void CuanticEngine::process(float* const* channels, int numChannels, int numSamples) noexcept
{
    if (! prepared_ || numChannels <= 0 || numSamples <= 0)
        return;

    const int nch = numChannels < numChannels_ ? numChannels : numChannels_;

    for (int n = 0; n < numSamples; ++n)
    {
        const float inG  = inputTrimGain_.getNext();
        const float outG = outputTrimGain_.getNext();
        const float mix  = bypassMix_.getNext(); // 1 active, 0 bypass

        for (int ch = 0; ch < nch; ++ch)
        {
            const float dry = channels[ch][n];

            // --- EQ signal chain (per-channel independent state) ---
            float wet = dry * inG;
            wet = midBell_[ch].processSample(wet);
            // (further bands inserted here in later phases)
            wet *= outG;

            // Smooth, level-safe bypass: crossfade wet <-> dry.
            channels[ch][n] = dry + (wet - dry) * mix;
        }
    }
}

} // namespace cuantic
