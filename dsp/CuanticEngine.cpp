// Cuantic EQ — DSP engine implementation.

#include "CuanticEngine.h"

#include <cmath>

namespace cuantic {

// Smoothing time for continuous gain-type parameters and the bypass crossfade.
static constexpr double kSmoothSeconds = 0.02; // 20 ms

float CuanticEngine::dbToGain(float db) noexcept
{
    return std::pow(10.0f, db * 0.05f);
}

double CuanticEngine::butterworthQ(int k, int nSections) noexcept
{
    // A cascade of nSections 2nd-order sections realises a Butterworth of order
    // M = 2*nSections. Section k has Q = 1 / (2 cos(theta_k)),
    // theta_k = pi(2k+1)/(2M).
    const int M = 2 * nSections;
    const double theta = M_PI * (2.0 * k + 1.0) / (2.0 * M);
    const double c = std::cos(theta);
    return 1.0 / (2.0 * (c > 1e-9 ? c : 1e-9));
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

    inputTrimGain_.setCurrentAndTarget(dbToGain(params_.inputTrimDb));
    outputTrimGain_.setCurrentAndTarget(dbToGain(params_.outputTrimDb));
    bypassMix_.setCurrentAndTarget(params_.globalBypass ? 0.0f : 1.0f);

    for (auto& ch : channels_) ch.reset();
    haveCache_ = false;         // force full coefficient recompute
    updateCoefficients();
}

void CuanticEngine::reset() noexcept
{
    inputTrimGain_.setCurrentAndTarget(dbToGain(params_.inputTrimDb));
    outputTrimGain_.setCurrentAndTarget(dbToGain(params_.outputTrimDb));
    bypassMix_.setCurrentAndTarget(params_.globalBypass ? 0.0f : 1.0f);
    for (auto& ch : channels_) ch.reset();
}

void CuanticEngine::setHpfCoeffs(int section, const BiquadCoeffs& c) noexcept
{
    for (auto& ch : channels_) ch.hpf[section].setCoeffs(c);
}

void CuanticEngine::setLpfCoeffs(int section, const BiquadCoeffs& c) noexcept
{
    for (auto& ch : channels_) ch.lpf[section].setCoeffs(c);
}

void CuanticEngine::updateCoefficients() noexcept
{
    const CuanticParams& p = params_;
    const bool first = ! haveCache_;

    // --- HPF cascade ---
    if (first || p.hpfSlope != cached_.hpfSlope || p.hpfFreqHz != cached_.hpfFreqHz)
    {
        hpfSections_ = slopeToSections(p.hpfSlope);
        for (int k = 0; k < hpfSections_; ++k)
            setHpfCoeffs(k, coeff::highPass(p.hpfFreqHz, butterworthQ(k, hpfSections_), sampleRate_));
    }

    // --- LPF cascade ---
    if (first || p.lpfSlope != cached_.lpfSlope || p.lpfFreqHz != cached_.lpfFreqHz)
    {
        lpfSections_ = slopeToSections(p.lpfSlope);
        for (int k = 0; k < lpfSections_; ++k)
            setLpfCoeffs(k, coeff::lowPass(p.lpfFreqHz, butterworthQ(k, lpfSections_), sampleRate_));
    }

    // --- Low shelf ---
    if (first || p.lowShelfFreqHz != cached_.lowShelfFreqHz ||
        p.lowShelfGainDb != cached_.lowShelfGainDb || p.lowShelfSlope != cached_.lowShelfSlope)
    {
        const BiquadCoeffs c = coeff::lowShelf(p.lowShelfFreqHz, p.lowShelfSlope,
                                               p.lowShelfGainDb, sampleRate_);
        for (auto& ch : channels_) ch.lowShelf.setCoeffs(c);
    }

    // --- Low-mid bell ---
    if (first || p.lowMidFreqHz != cached_.lowMidFreqHz ||
        p.lowMidGainDb != cached_.lowMidGainDb || p.lowMidQ != cached_.lowMidQ)
    {
        const BiquadCoeffs c = coeff::bell(p.lowMidFreqHz, p.lowMidQ, p.lowMidGainDb, sampleRate_);
        for (auto& ch : channels_) ch.lowMid.setCoeffs(c);
    }

    // --- Mid bell ---
    if (first || p.midFreqHz != cached_.midFreqHz ||
        p.midGainDb != cached_.midGainDb || p.midQ != cached_.midQ)
    {
        const BiquadCoeffs c = coeff::bell(p.midFreqHz, p.midQ, p.midGainDb, sampleRate_);
        for (auto& ch : channels_) ch.mid.setCoeffs(c);
    }

    // --- High-mid bell (static; dynamic modulation added in Phase 5) ---
    if (first || p.highMidFreqHz != cached_.highMidFreqHz ||
        p.highMidGainDb != cached_.highMidGainDb || p.highMidQ != cached_.highMidQ)
    {
        const BiquadCoeffs c = coeff::bell(p.highMidFreqHz, p.highMidQ, p.highMidGainDb, sampleRate_);
        for (auto& ch : channels_) ch.highMid.setCoeffs(c);
    }

    // --- High shelf ---
    if (first || p.highShelfFreqHz != cached_.highShelfFreqHz ||
        p.highShelfGainDb != cached_.highShelfGainDb || p.highShelfSlope != cached_.highShelfSlope)
    {
        const BiquadCoeffs c = coeff::highShelf(p.highShelfFreqHz, p.highShelfSlope,
                                                p.highShelfGainDb, sampleRate_);
        for (auto& ch : channels_) ch.highShelf.setCoeffs(c);
    }

    cached_ = p;
    haveCache_ = true;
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
    const int hpN = hpfSections_;
    const int lpN = lpfSections_;

    for (int n = 0; n < numSamples; ++n)
    {
        const float inG  = inputTrimGain_.getNext();
        const float outG = outputTrimGain_.getNext();
        const float mix  = bypassMix_.getNext(); // 1 active, 0 bypass

        for (int ch = 0; ch < nch; ++ch)
        {
            ChannelStrip& s = channels_[ch];
            const float dry = channels[ch][n];

            float wet = dry * inG;
            for (int k = 0; k < hpN; ++k) wet = s.hpf[k].processSample(wet);
            wet = s.lowShelf.processSample(wet);
            wet = s.lowMid.processSample(wet);
            wet = s.mid.processSample(wet);
            wet = s.highMid.processSample(wet);
            wet = s.highShelf.processSample(wet);
            for (int k = 0; k < lpN; ++k) wet = s.lpf[k].processSample(wet);
            // (Console saturation inserted here in Phase 9)
            wet *= outG;

            channels[ch][n] = dry + (wet - dry) * mix;
        }
    }
}

} // namespace cuantic
