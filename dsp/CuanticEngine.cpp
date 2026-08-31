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
}

void CuanticEngine::reset() noexcept
{
    inputTrimGain_.setCurrentAndTarget(dbToGain(params_.inputTrimDb));
    outputTrimGain_.setCurrentAndTarget(dbToGain(params_.outputTrimDb));
    bypassMix_.setCurrentAndTarget(params_.globalBypass ? 0.0f : 1.0f);
}

void CuanticEngine::setParameters(const CuanticParams& p) noexcept
{
    params_ = p;
    inputTrimGain_.setTarget(dbToGain(p.inputTrimDb));
    outputTrimGain_.setTarget(dbToGain(p.outputTrimDb));
    bypassMix_.setTarget(p.globalBypass ? 0.0f : 1.0f);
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

            // --- EQ signal chain (Phase 1: identity between the trims) ---
            float wet = dry * inG;
            // (chain inserted here in later phases)
            wet *= outG;

            // Smooth, level-safe bypass: crossfade wet <-> dry.
            channels[ch][n] = dry + (wet - dry) * mix;
        }
    }
}

} // namespace cuantic
