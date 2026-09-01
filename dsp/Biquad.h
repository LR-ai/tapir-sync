// Cuantic EQ — 2nd-order IIR biquad + RBJ coefficient design (JUCE-free).
//
// Transposed Direct Form II state variables per channel section. Coefficients
// are designed with the Robert Bristow-Johnson (RBJ) Audio EQ Cookbook formulas
// and always normalised by a0.
//
// Design functions are pure (no state); state lives in Biquad. Frequencies are
// clamped to a safe margin below Nyquist for stability.

#pragma once

#include <cmath>

namespace cuantic {

// Portable pi (MSVC does not define M_PI without _USE_MATH_DEFINES).
constexpr double kPi = 3.14159265358979323846;

// Normalised biquad coefficients (a0 folded to 1).
struct BiquadCoeffs {
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f;
    float a1 = 0.0f, a2 = 0.0f;

    // Identity (pass-through) coefficients.
    static constexpr BiquadCoeffs identity() { return { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f }; }
};

// Magnitude response |H(e^jw)| of a normalised biquad at frequency f (Hz).
inline double biquadMagnitude(const BiquadCoeffs& c, double freqHz, double sampleRate)
{
    const double w = 2.0 * kPi * freqHz / sampleRate;
    const double cw = std::cos(w), sw = std::sin(w);
    // Evaluate H(z) at z = e^{jw} via real/imag parts of numerator/denominator.
    const double numRe = c.b0 + c.b1 * cw + c.b2 * std::cos(2.0 * w);
    const double numIm = -(c.b1 * sw + c.b2 * std::sin(2.0 * w));
    const double denRe = 1.0 + c.a1 * cw + c.a2 * std::cos(2.0 * w);
    const double denIm = -(c.a1 * sw + c.a2 * std::sin(2.0 * w));
    const double numMag = std::sqrt(numRe * numRe + numIm * numIm);
    const double denMag = std::sqrt(denRe * denRe + denIm * denIm);
    return denMag > 0.0 ? numMag / denMag : 0.0;
}

// ---------------------------------------------------------------------------
// Coefficient design (RBJ cookbook). All return a0-normalised coefficients.
// ---------------------------------------------------------------------------
namespace coeff {

// Clamp a frequency to (0, ~0.49*fs] so filters stay stable near Nyquist.
inline double clampFreq(double freqHz, double sampleRate)
{
    const double maxF = 0.49 * sampleRate;
    if (freqHz < 1.0)      freqHz = 1.0;
    if (freqHz > maxF)     freqHz = maxF;
    return freqHz;
}

// Peaking / bell EQ.
inline BiquadCoeffs bell(double freqHz, double q, double gainDb, double sampleRate)
{
    freqHz = clampFreq(freqHz, sampleRate);
    if (q < 1.0e-4) q = 1.0e-4;

    const double A     = std::pow(10.0, gainDb / 40.0);
    const double w0    = 2.0 * kPi * freqHz / sampleRate;
    const double cw    = std::cos(w0);
    const double sw    = std::sin(w0);
    const double alpha = sw / (2.0 * q);

    const double b0 = 1.0 + alpha * A;
    const double b1 = -2.0 * cw;
    const double b2 = 1.0 - alpha * A;
    const double a0 = 1.0 + alpha / A;
    const double a1 = -2.0 * cw;
    const double a2 = 1.0 - alpha / A;

    return { (float) (b0 / a0), (float) (b1 / a0), (float) (b2 / a0),
             (float) (a1 / a0), (float) (a2 / a0) };
}

// Low shelf. `slope` is the RBJ shelf slope S in (0, 1].
inline BiquadCoeffs lowShelf(double freqHz, double slopeS, double gainDb, double sampleRate)
{
    freqHz = clampFreq(freqHz, sampleRate);
    if (slopeS < 1.0e-3) slopeS = 1.0e-3;
    if (slopeS > 1.0)    slopeS = 1.0;

    const double A  = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * freqHz / sampleRate;
    const double cw = std::cos(w0);
    const double sw = std::sin(w0);
    // alpha = (sin/2) * sqrt( (A + 1/A)(1/S - 1) + 2 )
    const double alpha = (sw / 2.0) * std::sqrt((A + 1.0 / A) * (1.0 / slopeS - 1.0) + 2.0);
    const double twoSqrtAalpha = 2.0 * std::sqrt(A) * alpha;

    const double b0 =      A * ((A + 1.0) - (A - 1.0) * cw + twoSqrtAalpha);
    const double b1 =  2.0 * A * ((A - 1.0) - (A + 1.0) * cw);
    const double b2 =      A * ((A + 1.0) - (A - 1.0) * cw - twoSqrtAalpha);
    const double a0 =           (A + 1.0) + (A - 1.0) * cw + twoSqrtAalpha;
    const double a1 = -2.0 *    ((A - 1.0) + (A + 1.0) * cw);
    const double a2 =           (A + 1.0) + (A - 1.0) * cw - twoSqrtAalpha;

    return { (float) (b0 / a0), (float) (b1 / a0), (float) (b2 / a0),
             (float) (a1 / a0), (float) (a2 / a0) };
}

// High shelf. `slope` is the RBJ shelf slope S in (0, 1].
inline BiquadCoeffs highShelf(double freqHz, double slopeS, double gainDb, double sampleRate)
{
    freqHz = clampFreq(freqHz, sampleRate);
    if (slopeS < 1.0e-3) slopeS = 1.0e-3;
    if (slopeS > 1.0)    slopeS = 1.0;

    const double A  = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * freqHz / sampleRate;
    const double cw = std::cos(w0);
    const double sw = std::sin(w0);
    const double alpha = (sw / 2.0) * std::sqrt((A + 1.0 / A) * (1.0 / slopeS - 1.0) + 2.0);
    const double twoSqrtAalpha = 2.0 * std::sqrt(A) * alpha;

    const double b0 =      A * ((A + 1.0) + (A - 1.0) * cw + twoSqrtAalpha);
    const double b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cw);
    const double b2 =      A * ((A + 1.0) + (A - 1.0) * cw - twoSqrtAalpha);
    const double a0 =           (A + 1.0) - (A - 1.0) * cw + twoSqrtAalpha;
    const double a1 =  2.0 *    ((A - 1.0) - (A + 1.0) * cw);
    const double a2 =           (A + 1.0) - (A - 1.0) * cw - twoSqrtAalpha;

    return { (float) (b0 / a0), (float) (b1 / a0), (float) (b2 / a0),
             (float) (a1 / a0), (float) (a2 / a0) };
}

// Band-pass (constant 0 dB peak gain). Used for the dynamic-band detector so it
// reacts to energy in the band, not the full-band level.
inline BiquadCoeffs bandPass(double freqHz, double q, double sampleRate)
{
    freqHz = clampFreq(freqHz, sampleRate);
    if (q < 1.0e-4) q = 1.0e-4;

    const double w0    = 2.0 * kPi * freqHz / sampleRate;
    const double cw    = std::cos(w0);
    const double sw    = std::sin(w0);
    const double alpha = sw / (2.0 * q);

    const double b0 =  alpha;
    const double b1 =  0.0;
    const double b2 = -alpha;
    const double a0 =  1.0 + alpha;
    const double a1 = -2.0 * cw;
    const double a2 =  1.0 - alpha;

    return { (float) (b0 / a0), (float) (b1 / a0), (float) (b2 / a0),
             (float) (a1 / a0), (float) (a2 / a0) };
}

// 2nd-order high-pass (12 dB/oct section, Q).
inline BiquadCoeffs highPass(double freqHz, double q, double sampleRate)
{
    freqHz = clampFreq(freqHz, sampleRate);
    if (q < 1.0e-4) q = 1.0e-4;

    const double w0    = 2.0 * kPi * freqHz / sampleRate;
    const double cw    = std::cos(w0);
    const double sw    = std::sin(w0);
    const double alpha = sw / (2.0 * q);

    const double b0 =  (1.0 + cw) / 2.0;
    const double b1 = -(1.0 + cw);
    const double b2 =  (1.0 + cw) / 2.0;
    const double a0 =   1.0 + alpha;
    const double a1 =  -2.0 * cw;
    const double a2 =   1.0 - alpha;

    return { (float) (b0 / a0), (float) (b1 / a0), (float) (b2 / a0),
             (float) (a1 / a0), (float) (a2 / a0) };
}

// 2nd-order low-pass (12 dB/oct section, Q).
inline BiquadCoeffs lowPass(double freqHz, double q, double sampleRate)
{
    freqHz = clampFreq(freqHz, sampleRate);
    if (q < 1.0e-4) q = 1.0e-4;

    const double w0    = 2.0 * kPi * freqHz / sampleRate;
    const double cw    = std::cos(w0);
    const double sw    = std::sin(w0);
    const double alpha = sw / (2.0 * q);

    const double b0 =  (1.0 - cw) / 2.0;
    const double b1 =   1.0 - cw;
    const double b2 =  (1.0 - cw) / 2.0;
    const double a0 =   1.0 + alpha;
    const double a1 =  -2.0 * cw;
    const double a2 =   1.0 - alpha;

    return { (float) (b0 / a0), (float) (b1 / a0), (float) (b2 / a0),
             (float) (a1 / a0), (float) (a2 / a0) };
}

} // namespace coeff

// ---------------------------------------------------------------------------
// Biquad — one 2nd-order section with per-instance state (Transposed DF-II).
// One instance per channel per section.
// ---------------------------------------------------------------------------
class Biquad {
public:
    void setCoeffs(const BiquadCoeffs& c) noexcept { c_ = c; }
    const BiquadCoeffs& coeffs() const noexcept { return c_; }

    void reset() noexcept { z1_ = z2_ = 0.0f; }

    inline float processSample(float x) noexcept
    {
        const float y = c_.b0 * x + z1_;
        z1_ = flush(c_.b1 * x - c_.a1 * y + z2_);
        z2_ = flush(c_.b2 * x - c_.a2 * y);
        return y;
    }

private:
    // Flush subnormals to zero to avoid denormal CPU penalties in the feedback
    // state. Cheap, branch-predictable, and portable.
    static inline float flush(float v) noexcept
    {
        return (v < 1.0e-25f && v > -1.0e-25f) ? 0.0f : v;
    }


private:
    BiquadCoeffs c_ = BiquadCoeffs::identity();
    float z1_ = 0.0f, z2_ = 0.0f;
};

} // namespace cuantic
