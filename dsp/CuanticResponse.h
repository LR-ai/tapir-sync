// Cuantic EQ — analytic total magnitude response (JUCE-free).
//
// Computes the static EQ magnitude at a frequency from a CuanticParams, using
// the SAME coefficient-design functions as the audio engine, so the UI curve
// matches the DSP exactly. The dynamic band is drawn at its static gain (the
// live reduction is metered separately).

#pragma once

#include "CuanticParameters.h"
#include "Biquad.h"

#include <cmath>

namespace cuantic {

// Butterworth section Q (matches CuanticEngine::butterworthQ).
inline double responseButterworthQ(int k, int nSections)
{
    const int M = 2 * nSections;
    const double theta = M_PI * (2.0 * k + 1.0) / (2.0 * M);
    const double c = std::cos(theta);
    return 1.0 / (2.0 * (c > 1e-9 ? c : 1e-9));
}

// Total magnitude (linear) of the whole static chain at freqHz.
inline double totalMagnitude(const CuanticParams& p, double freqHz, double sampleRate)
{
    double mag = 1.0;
    const float amt = p.amountPercent * 0.01f; // Amount scales band gains (matches DSP)

    // HPF cascade.
    {
        const int sec = slopeToSections(p.hpfSlope);
        for (int k = 0; k < sec; ++k)
            mag *= biquadMagnitude(coeff::highPass(p.hpfFreqHz, responseButterworthQ(k, sec), sampleRate),
                                   freqHz, sampleRate);
    }
    mag *= biquadMagnitude(coeff::lowShelf(p.lowShelfFreqHz, p.lowShelfSlope, p.lowShelfGainDb * amt, sampleRate), freqHz, sampleRate);
    mag *= biquadMagnitude(coeff::bell(p.lowMidFreqHz, p.lowMidQ, p.lowMidGainDb * amt, sampleRate), freqHz, sampleRate);
    mag *= biquadMagnitude(coeff::bell(p.midFreqHz, p.midQ, p.midGainDb * amt, sampleRate), freqHz, sampleRate);
    mag *= biquadMagnitude(coeff::bell(p.highMidFreqHz, p.highMidQ, p.highMidGainDb * amt, sampleRate), freqHz, sampleRate);
    mag *= biquadMagnitude(coeff::highShelf(p.highShelfFreqHz, p.highShelfSlope, p.highShelfGainDb * amt, sampleRate), freqHz, sampleRate);
    {
        const int sec = slopeToSections(p.lpfSlope);
        for (int k = 0; k < sec; ++k)
            mag *= biquadMagnitude(coeff::lowPass(p.lpfFreqHz, responseButterworthQ(k, sec), sampleRate),
                                   freqHz, sampleRate);
    }
    return mag;
}

inline double totalMagnitudeDb(const CuanticParams& p, double freqHz, double sampleRate)
{
    const double m = totalMagnitude(p, freqHz, sampleRate);
    return 20.0 * std::log10(m > 1e-12 ? m : 1e-12);
}

} // namespace cuantic
