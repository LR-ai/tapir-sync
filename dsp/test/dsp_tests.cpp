// Cuantic EQ — DSP core acceptance / unit tests.
//
// Runs the JUCE-free DSP engine through the acceptance checks defined in
// docs/IMPLEMENTATION_PLAN.md. Exits 0 on success, non-zero on any failure.
// Tests are added phase by phase.

#include "../CuanticEngine.h"
#include "test_utils.h"

#include <cmath>
#include <random>
#include <vector>

using namespace cuantic;
using namespace cuantictest;

namespace {

constexpr double kPi = 3.14159265358979323846;

// A stereo scratch buffer with channel pointers, for driving the engine.
struct Stereo {
    std::vector<float> l, r;
    float* ptrs[2];

    explicit Stereo(int n) : l(n, 0.0f), r(n, 0.0f)
    {
        ptrs[0] = l.data();
        ptrs[1] = r.data();
    }
    int size() const { return (int) l.size(); }
};

// Run the engine over a stereo buffer in place (single call).
void run(CuanticEngine& eng, Stereo& s)
{
    eng.process(s.ptrs, 2, s.size());
}

// Fill both channels with white noise (deterministic seed).
void fillNoise(Stereo& s, float amp = 0.25f, unsigned seed = 1234)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> d(-amp, amp);
    for (int i = 0; i < s.size(); ++i)
    {
        s.l[i] = d(rng);
        s.r[i] = d(rng);
    }
}

// ---------------------------------------------------------------------------
// Phase 1 — params skeleton, trims, smooth bypass, transparency.
// ---------------------------------------------------------------------------
void runPhase1(double fs)
{
    std::printf("[Phase 1] fs=%.0f\n", fs);

    // --- 1. Transparency with default (flat) params ---
    {
        CuanticEngine eng;
        eng.prepare(fs, 2);
        eng.setParameters(CuanticParams{});   // all defaults -> transparent

        Stereo in(2048);
        fillNoise(in);
        Stereo out(2048);
        out.l = in.l; out.r = in.r;
        run(eng, out);

        check(isFiniteBuf(out.l.data(), out.size()), "P1 default: L finite");
        check(maxAbsDiff(in.l.data(), out.l.data(), in.size()) < 1e-6,
              "P1 default flat: L transparent");
        check(maxAbsDiff(in.r.data(), out.r.data(), in.size()) < 1e-6,
              "P1 default flat: R transparent");
    }

    // --- 2. Input trim +6 dB -> ~ x1.995 steady state ---
    {
        CuanticEngine eng;
        eng.prepare(fs, 2);
        CuanticParams p;
        p.inputTrimDb = 6.0f;
        eng.setParameters(p);

        Stereo s(8192);
        for (int i = 0; i < s.size(); ++i) { s.l[i] = 0.5f; s.r[i] = 0.5f; }
        run(eng, s);

        const float expected = 0.5f * std::pow(10.0f, 6.0f / 20.0f);
        // Check the settled tail (after the 20 ms ramp).
        check(std::fabs(s.l[s.size() - 1] - expected) < 1e-4,
              "P1 inputTrim +6 dB settled gain");
    }

    // --- 3. Input +6 / Output -6 -> net unity ---
    {
        CuanticEngine eng;
        eng.prepare(fs, 2);
        CuanticParams p;
        p.inputTrimDb = 6.0f;
        p.outputTrimDb = -6.0f;
        eng.setParameters(p);

        Stereo s(8192);
        for (int i = 0; i < s.size(); ++i) { s.l[i] = 0.5f; s.r[i] = 0.5f; }
        run(eng, s);
        check(std::fabs(s.l[s.size() - 1] - 0.5f) < 1e-4,
              "P1 +6/-6 trims net unity");
    }

    // --- 4. Bypass restores dry even with trims engaged ---
    {
        CuanticEngine eng;
        eng.prepare(fs, 2);
        CuanticParams p;
        p.inputTrimDb = 6.0f;
        p.globalBypass = true;
        eng.setParameters(p);

        Stereo in(8192);
        fillNoise(in);
        Stereo out(8192);
        out.l = in.l; out.r = in.r;
        run(eng, out);

        // Compare the settled tail (bypass crossfade has completed).
        const int tail = 2048;
        const int off = out.size() - tail;
        check(maxAbsDiff(in.l.data() + off, out.l.data() + off, tail) < 1e-6,
              "P1 bypass settled: dry restored");
    }

    // --- 5. No L/R bleed ---
    {
        CuanticEngine eng;
        eng.prepare(fs, 2);
        CuanticParams p;
        p.inputTrimDb = 12.0f;   // exercise processing on L
        eng.setParameters(p);

        Stereo s(4096);
        for (int i = 0; i < s.size(); ++i) { s.l[i] = std::sin(i * 0.1f); s.r[i] = 0.0f; }
        run(eng, s);
        check(peak(s.r.data(), s.size()) < 1e-9, "P1 no L->R bleed");
    }
}

// Measure the steady-state gain (dB) an engine applies to a pure sine at
// frequency f. Feeds a long sine, discards the transient, compares output RMS
// to input RMS over the settled tail.
double measureGainDb(CuanticEngine& eng, double f, double fs, int n = 32768)
{
    Stereo s(n);
    for (int i = 0; i < n; ++i)
    {
        const float v = (float) std::sin(2.0 * kPi * f * i / fs);
        s.l[i] = v; s.r[i] = v;
    }
    std::vector<float> inCopy = s.l;
    run(eng, s);

    // Use the second half as the settled region (skip smoothing transient).
    const int off = n / 2;
    const double ri = rms(inCopy.data() + off, n - off);
    const double ro = rms(s.l.data() + off, n - off);
    return 20.0 * std::log10(ro / (ri > 0.0 ? ri : 1e-12));
}

// ---------------------------------------------------------------------------
// Phase 2 — single RBJ bell band (stereo), transparency / reciprocity / freq.
// ---------------------------------------------------------------------------
void runPhase2(double fs)
{
    std::printf("[Phase 2] fs=%.0f\n", fs);

    // Bell at 0 dB is transparent.
    {
        CuanticEngine eng; eng.prepare(fs, 2);
        CuanticParams p; p.midFreqHz = 1000.0f; p.midGainDb = 0.0f; p.midQ = 1.0f;
        eng.setParameters(p);
        Stereo in(4096); fillNoise(in);
        Stereo out(4096); out.l = in.l; out.r = in.r;
        run(eng, out);
        check(maxAbsDiff(in.l.data(), out.l.data(), in.size()) < 1e-5,
              "P2 bell 0 dB transparent");
    }

    // Frequency response: +6 dB bell at 1 kHz reads ~+6 dB at center, ~0 far off.
    {
        CuanticEngine eng; eng.prepare(fs, 2);
        CuanticParams p; p.midFreqHz = 1000.0f; p.midGainDb = 6.0f; p.midQ = 2.0f;
        eng.setParameters(p);
        const double atCenter = measureGainDb(eng, 1000.0, fs);
        check(std::fabs(atCenter - 6.0) < 0.25, "P2 bell +6 dB at center");

        CuanticEngine eng2; eng2.prepare(fs, 2); eng2.setParameters(p);
        const double farOff = measureGainDb(eng2, 60.0, fs);
        check(std::fabs(farOff) < 0.6, "P2 bell ~flat far below center");
    }

    // Reciprocity: +6 dB then -6 dB (same f/Q) ≈ unity.
    {
        CuanticParams up; up.midFreqHz = 1000.0f; up.midGainDb = 6.0f; up.midQ = 1.5f;
        CuanticParams dn = up; dn.midGainDb = -6.0f;
        CuanticEngine e1; e1.prepare(fs, 2); e1.setParameters(up);
        CuanticEngine e2; e2.prepare(fs, 2); e2.setParameters(dn);

        const int n = 32768;
        Stereo s(n);
        for (int i = 0; i < n; ++i)
        {
            const float v = (float) std::sin(2.0 * kPi * 1000.0 * i / fs);
            s.l[i] = v; s.r[i] = v;
        }
        std::vector<float> inCopy = s.l;
        run(e1, s); run(e2, s);
        const int off = n / 2;
        const double diff = maxAbsDiff(inCopy.data() + off, s.l.data() + off, n - off);
        check(diff < 1e-3, "P2 reciprocity +6/-6 ≈ unity");
    }

    // Independent stereo state: only L excited, R must stay silent.
    {
        CuanticEngine eng; eng.prepare(fs, 2);
        CuanticParams p; p.midGainDb = 9.0f;
        eng.setParameters(p);
        Stereo s(4096);
        for (int i = 0; i < s.size(); ++i) { s.l[i] = std::sin(i * 0.05f); s.r[i] = 0.0f; }
        run(eng, s);
        check(peak(s.r.data(), s.size()) < 1e-9, "P2 bell no L->R bleed");
    }
}

// Measure gain (dB) with a fresh engine at frequency f for params p.
double gainAt(const CuanticParams& p, double f, double fs)
{
    CuanticEngine eng; eng.prepare(fs, 2); eng.setParameters(p);
    return measureGainDb(eng, f, fs);
}

// ---------------------------------------------------------------------------
// Phase 3 — full static chain + HPF/LPF slope cascades.
// ---------------------------------------------------------------------------
void runPhase3(double fs)
{
    std::printf("[Phase 3] fs=%.0f\n", fs);

    // Full chain, all bands neutral, filters Off -> exact identity.
    {
        CuanticEngine eng; eng.prepare(fs, 2);
        eng.setParameters(CuanticParams{});
        Stereo in(4096); fillNoise(in);
        Stereo out(4096); out.l = in.l; out.r = in.r;
        run(eng, out);
        check(maxAbsDiff(in.l.data(), out.l.data(), in.size()) < 1e-5,
              "P3 full chain flat transparent");
    }

    // Low shelf +6 dB: boosts lows, ~flat well above corner.
    {
        CuanticParams p; p.lowShelfFreqHz = 120.0f; p.lowShelfGainDb = 6.0f;
        check(std::fabs(gainAt(p, 30.0, fs) - 6.0) < 0.6, "P3 low shelf +6 at 30 Hz");
        check(std::fabs(gainAt(p, 8000.0, fs)) < 0.5,     "P3 low shelf flat at 8 kHz");
    }

    // High shelf +6 dB: boosts highs, ~flat well below corner.
    {
        CuanticParams p; p.highShelfFreqHz = 8000.0f; p.highShelfGainDb = 6.0f;
        const double hi = fs > 40000.0 ? 18000.0 : 0.45 * fs; // stay below Nyquist
        check(std::fabs(gainAt(p, hi, fs) - 6.0) < 0.9,   "P3 high shelf +6 up high");
        check(std::fabs(gainAt(p, 200.0, fs)) < 0.5,      "P3 high shelf flat at 200 Hz");
    }

    // Low-mid & high-mid bells hit their target gain at center.
    {
        CuanticParams p; p.lowMidFreqHz = 250.0f; p.lowMidGainDb = -8.0f; p.lowMidQ = 2.0f;
        check(std::fabs(gainAt(p, 250.0, fs) + 8.0) < 0.3, "P3 low-mid -8 at 250 Hz");

        CuanticParams q; q.highMidFreqHz = 4000.0f; q.highMidGainDb = 5.0f; q.highMidQ = 2.0f;
        check(std::fabs(gainAt(q, 4000.0, fs) - 5.0) < 0.3, "P3 high-mid +5 at 4 kHz");
    }

    // HPF slopes: -3 dB at cutoff, and exact Butterworth magnitude one octave
    // below cutoff = -10 log10(1 + 2^(2M)), M = 2*sections. This directly
    // pins the filter order (12/24/36/48 dB/oct).
    {
        const FilterSlope slopes[] = { FilterSlope::Slope12, FilterSlope::Slope24,
                                       FilterSlope::Slope36, FilterSlope::Slope48 };
        const double fc = 1000.0;
        for (auto sl : slopes)
        {
            const int sec = slopeToSections(sl);
            const int M = 2 * sec;
            const double expected = -10.0 * std::log10(1.0 + std::pow(2.0, 2.0 * M));
            CuanticParams p; p.hpfFreqHz = (float) fc; p.hpfSlope = sl;
            check(std::fabs(gainAt(p, fc, fs) + 3.01) < 0.6,
                  "P3 HPF -3dB at cutoff (" + std::to_string(12 * sec) + " dB/oct)");
            check(std::fabs(gainAt(p, fc / 2.0, fs) - expected) < 0.5,
                  "P3 HPF order matches " + std::to_string(12 * sec) + " dB/oct");
        }
    }

    // LPF slopes: same, measured one octave above cutoff.
    {
        const FilterSlope slopes[] = { FilterSlope::Slope12, FilterSlope::Slope24,
                                       FilterSlope::Slope36, FilterSlope::Slope48 };
        const double fc = 1000.0;
        for (auto sl : slopes)
        {
            const int sec = slopeToSections(sl);
            const int M = 2 * sec;
            const double expected = -10.0 * std::log10(1.0 + std::pow(2.0, 2.0 * M));
            CuanticParams p; p.lpfFreqHz = (float) fc; p.lpfSlope = sl;
            check(std::fabs(gainAt(p, fc, fs) + 3.01) < 0.6,
                  "P3 LPF -3dB at cutoff (" + std::to_string(12 * sec) + " dB/oct)");
            check(std::fabs(gainAt(p, fc * 2.0, fs) - expected) < 0.5,
                  "P3 LPF order matches " + std::to_string(12 * sec) + " dB/oct");
        }
    }
}

} // namespace

int main()
{
    std::printf("Cuantic EQ DSP tests\n");

    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        runPhase1(fs);
        runPhase2(fs);
        runPhase3(fs);
    }

    const int f = failureCount();
    std::printf(f == 0 ? "\nALL PASSED\n" : "\n%d CHECK(S) FAILED\n", f);
    return f == 0 ? 0 : 1;
}
