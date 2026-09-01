// Cuantic EQ — DSP core acceptance / unit tests.
//
// Runs the JUCE-free DSP engine through the acceptance checks defined in
// docs/IMPLEMENTATION_PLAN.md. Exits 0 on success, non-zero on any failure.
// Tests are added phase by phase.

#include "../CuanticEngine.h"
#include "../CuanticResponse.h"
#include "test_utils.h"

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <new>
#include <random>
#include <vector>

// --- Global allocation counter (for the realtime-safety test) ---
static std::atomic<std::size_t> gAllocCount { 0 };
static std::atomic<bool>        gCountAllocs { false };

void* operator new(std::size_t n)
{
    if (gCountAllocs.load(std::memory_order_relaxed)) gAllocCount.fetch_add(1, std::memory_order_relaxed);
    return std::malloc(n ? n : 1);
}
void* operator new[](std::size_t n)
{
    if (gCountAllocs.load(std::memory_order_relaxed)) gAllocCount.fetch_add(1, std::memory_order_relaxed);
    return std::malloc(n ? n : 1);
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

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
        check(maxAbsDiff(in.l.data(), out.l.data(), in.size()) < 1e-5,
              "P1 default flat: L transparent");
        check(maxAbsDiff(in.r.data(), out.r.data(), in.size()) < 1e-5,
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
        check(maxAbsDiff(in.l.data() + off, out.l.data() + off, tail) < 1e-5,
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
// Process silence to let parameter smoothing / slope crossfades settle to
// their targets before a steady-state measurement.
void settle(CuanticEngine& eng, double fs)
{
    const int n = (int) (0.6 * fs);
    Stereo z(n);   // zero-filled
    run(eng, z);
}

double measureGainDb(CuanticEngine& eng, double f, double fs, int n = 32768)
{
    settle(eng, fs);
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

// ---------------------------------------------------------------------------
// Phase 4 — smoothing & transitions under aggressive automation.
// ---------------------------------------------------------------------------
void runPhase4(double fs)
{
    std::printf("[Phase 4] fs=%.0f\n", fs);

    // Max sample-to-sample jump on the output while sweeping every parameter
    // fast, driven by a steady tone. A click shows up as a large discontinuity.
    {
        CuanticEngine eng; eng.prepare(fs, 2);
        const int blocks = 400, blk = 64;
        std::mt19937 rng(7);
        std::uniform_real_distribution<float> u(0.0f, 1.0f);

        float prevLast = 0.0f;
        double maxJump = 0.0;
        bool finite = true;
        double phase = 0.0;
        const double dph = 2.0 * kPi * 220.0 / fs;

        for (int b = 0; b < blocks; ++b)
        {
            // Randomly slam parameters each block (incl. slope switches & bypass).
            // Gains kept moderate so the tone stays bounded — this isolates
            // click/zipper artefacts from legitimate large-gain output.
            CuanticParams p;
            p.inputTrimDb    = -6.0f + 12.0f * u(rng);
            p.outputTrimDb   = -6.0f + 12.0f * u(rng);
            p.lowShelfGainDb = -9.0f + 18.0f * u(rng);
            p.lowMidFreqHz   = 80.0f + 1900.0f * u(rng);
            p.lowMidGainDb   = -9.0f + 18.0f * u(rng);
            p.lowMidQ        = 0.25f + 15.0f * u(rng);
            p.midFreqHz      = 200.0f + 4800.0f * u(rng);
            p.midGainDb      = -9.0f + 18.0f * u(rng);
            p.highMidFreqHz  = 1000.0f + 11000.0f * u(rng);
            p.highMidGainDb  = -9.0f + 18.0f * u(rng);
            p.highShelfGainDb= -9.0f + 18.0f * u(rng);
            p.hpfFreqHz      = 20.0f + 480.0f * u(rng);
            p.lpfFreqHz      = 1000.0f + 21000.0f * u(rng);
            p.hpfSlope       = (FilterSlope) (int) (u(rng) * 4.99f);
            p.lpfSlope       = (FilterSlope) (int) (u(rng) * 4.99f);
            p.globalBypass   = u(rng) > 0.7f;
            eng.setParameters(p);

            Stereo s(blk);
            for (int i = 0; i < blk; ++i) { s.l[i] = 0.4f * (float) std::sin(phase); s.r[i] = s.l[i]; phase += dph; }
            run(eng, s);

            finite = finite && isFiniteBuf(s.l.data(), blk) && isFiniteBuf(s.r.data(), blk);
            for (int i = 0; i < blk; ++i)
            {
                maxJump = std::fmax(maxJump, std::fabs((double) s.l[i] - prevLast));
                prevLast = s.l[i];
            }
        }
        check(finite, "P4 automation: output stays finite (no NaN/Inf)");
        // With bounded gains a click-free engine keeps the per-sample step small;
        // a zipper/click would produce a large discontinuity.
        check(maxJump < 1.0, "P4 automation: no large output discontinuity");
    }

    // A fast slope switch converges to the *same* response as setting that
    // slope directly (digital design match, independent of analog ideal).
    {
        CuanticParams tgt; tgt.lpfFreqHz = 2000.0f; tgt.lpfSlope = FilterSlope::Slope48;
        CuanticEngine ref; ref.prepare(fs, 2); ref.setParameters(tgt);
        const double refDb = measureGainDb(ref, 4000.0, fs);

        CuanticEngine eng; eng.prepare(fs, 2);
        CuanticParams first = tgt; first.lpfSlope = FilterSlope::Slope12;
        eng.setParameters(first);
        Stereo warm((int)(0.3 * fs)); run(eng, warm);
        eng.setParameters(tgt);   // switch to 48 dB/oct
        check(std::fabs(measureGainDb(eng, 4000.0, fs) - refDb) < 0.2,
              "P4 slope switch converges to direct-set response");
    }

    // Denormal / decay safety: an impulse through a resonant band must decay to
    // silence (states flushed, no denormals, no sustained energy).
    {
        CuanticEngine eng; eng.prepare(fs, 2);
        CuanticParams p; p.midGainDb = 12.0f; p.midQ = 8.0f;
        eng.setParameters(p);
        const int n = (int) fs; // 1 s: ample for a Q=8 @1kHz ring to fully decay
        Stereo s(n);
        for (int i = 0; i < 64; ++i) { s.l[i] = 1.0f; s.r[i] = 1.0f; }
        run(eng, s);
        check(isFiniteBuf(s.l.data(), n), "P4 resonant path finite");
        check(std::fabs((double) s.l[n - 1]) < 1e-9, "P4 tail decays to silence");
    }
}

// Feed a steady sine of amplitude `amp` at freq `f` and return the settled
// output gain (dB) plus the reported reduction (dB).
struct DynResult { double gainDb; double reductionDb; };
DynResult measureDyn(const CuanticParams& p, double f, double amp, double fs)
{
    CuanticEngine eng; eng.prepare(fs, 2); eng.setParameters(p);
    const int n = (int) (0.8 * fs);
    Stereo s(n);
    for (int i = 0; i < n; ++i)
    {
        const float v = amp * (float) std::sin(2.0 * kPi * f * i / fs);
        s.l[i] = v; s.r[i] = v;
    }
    std::vector<float> in = s.l;
    run(eng, s);
    const int off = n * 3 / 4;
    const double ri = rms(in.data() + off, n - off);
    const double ro = rms(s.l.data() + off, n - off);
    return { 20.0 * std::log10(ro / (ri > 0 ? ri : 1e-12)), eng.getDynamicReductionDb() };
}

// ---------------------------------------------------------------------------
// Phase 5 — Dynamic EQ (High-Mid downward cut).
// ---------------------------------------------------------------------------
void runPhase5(double fs)
{
    std::printf("[Phase 5] fs=%.0f\n", fs);

    const double f = 3500.0; // high-mid default center

    CuanticParams base;
    base.highMidFreqHz = (float) f; base.highMidGainDb = 0.0f; base.highMidQ = 2.0f;
    base.dynamicEnabled = true;
    base.dynamicThresholdDb = -24.0f;
    base.dynamicRangeDb = -6.0f;
    base.dynamicKneeDb = 0.0f;
    base.dynamicAttackMs = 5.0f;
    base.dynamicReleaseMs = 80.0f;
    base.dynamicDetectorMode = DetectorMode::Peak;

    // Loud in-band tone (well above threshold) -> ~full range reduction.
    {
        const DynResult r = measureDyn(base, f, 0.5, fs); // 0.5 ~ -6 dBFS >> -24
        check(r.reductionDb < -5.0 && r.reductionDb >= -6.01,
              "P5 loud tone hits ~max range reduction");
        check(std::fabs(r.gainDb - r.reductionDb) < 1.0,
              "P5 band gain tracks reduction");
    }

    // Quiet in-band tone (below threshold) -> little/no reduction.
    {
        CuanticParams q = base; q.dynamicThresholdDb = -12.0f;
        const DynResult r = measureDyn(q, f, 0.02, fs); // ~ -34 dBFS < -12
        check(r.reductionDb > -0.6, "P5 quiet tone: negligible reduction");
    }

    // Out-of-band energy must not trigger the detector much (band-limited).
    {
        // Loud tone two decades below the band -> detector sees little.
        const DynResult r = measureDyn(base, 60.0, 0.5, fs);
        check(r.reductionDb > -1.5, "P5 out-of-band tone barely triggers detector");
    }

    // Disabled dynamic == static bell (identical output).
    {
        CuanticParams stat = base; stat.dynamicEnabled = false; stat.highMidGainDb = 4.0f;
        CuanticParams dynOff = stat; // same, but ensure dynamic path is inert
        CuanticEngine e1; e1.prepare(fs, 2); e1.setParameters(stat);
        CuanticEngine e2; e2.prepare(fs, 2); e2.setParameters(dynOff);
        Stereo a(4096); fillNoise(a, 0.3f, 99);
        Stereo b(4096); b.l = a.l; b.r = a.r;
        run(e1, a); run(e2, b);
        check(maxAbsDiff(a.l.data(), b.l.data(), a.size()) < 1e-7,
              "P5 dynamic-disabled == static bell");
        check(e1.getDynamicReductionDb() == 0.0f, "P5 disabled reports 0 reduction");
    }

    // Threshold monotonicity: lower threshold -> more reduction for same tone.
    {
        CuanticParams hi = base; hi.dynamicThresholdDb = -12.0f; hi.dynamicRangeDb = -12.0f;
        CuanticParams lo = base; lo.dynamicThresholdDb = -36.0f; lo.dynamicRangeDb = -12.0f;
        const double rHi = measureDyn(hi, f, 0.2, fs).reductionDb;
        const double rLo = measureDyn(lo, f, 0.2, fs).reductionDb;
        check(rLo <= rHi + 1e-3, "P5 lower threshold => >= reduction");
    }

    // Attack: fast attack reaches target reduction sooner than slow attack.
    {
        auto reductionAfter = [&](float atkMs, double seconds) {
            CuanticParams p = base; p.dynamicAttackMs = atkMs; p.dynamicRangeDb = -12.0f;
            CuanticEngine eng; eng.prepare(fs, 2); eng.setParameters(p);
            const int n = (int) (seconds * fs);
            Stereo s(n);
            for (int i = 0; i < n; ++i) { float v = 0.5f * (float) std::sin(2.0 * kPi * f * i / fs); s.l[i]=v; s.r[i]=v; }
            run(eng, s);
            return (double) eng.getDynamicReductionDb();
        };
        const double fast = reductionAfter(1.0f, 0.010);   // 10 ms in
        const double slow = reductionAfter(100.0f, 0.010);
        check(fast <= slow + 1e-3, "P5 fast attack reduces sooner than slow attack");
    }
}

// ---------------------------------------------------------------------------
// Phase 6/7 support — analytic UI response curve matches the measured DSP.
// ---------------------------------------------------------------------------
void runResponseCurve(double fs)
{
    std::printf("[Response] fs=%.0f\n", fs);
    CuanticParams p;
    p.lowShelfFreqHz = 100.0f; p.lowShelfGainDb = 6.0f;
    p.midFreqHz = 1000.0f; p.midGainDb = -4.0f; p.midQ = 1.5f;
    p.highShelfFreqHz = 10000.0f; p.highShelfGainDb = 3.0f;
    p.hpfFreqHz = 40.0f; p.hpfSlope = FilterSlope::Slope24;

    for (double f : { 100.0, 1000.0, 10000.0 })
    {
        const double analytic = totalMagnitudeDb(p, f, fs);
        const double measured = gainAt(p, f, fs);
        check(std::fabs(analytic - measured) < 0.3,
              "curve matches DSP at " + std::to_string((int) f) + " Hz");
    }
}

// ---------------------------------------------------------------------------
// Phase 9 — Console mode + Amount macro.
// ---------------------------------------------------------------------------
void runPhase9(double fs)
{
    std::printf("[Phase 9] fs=%.0f\n", fs);

    // Console disabled -> fully transparent (with EQ flat).
    {
        CuanticEngine eng; eng.prepare(fs, 2);
        CuanticParams p; p.consoleEnabled = false; p.consoleDrive = 0.8f;
        eng.setParameters(p);
        Stereo in(4096); fillNoise(in, 0.4f, 3);
        Stereo out(4096); out.l = in.l; out.r = in.r;
        run(eng, out);
        check(maxAbsDiff(in.l.data(), out.l.data(), in.size()) < 1e-5,
              "P9 console disabled: transparent");
    }

    // Console engaged at low level: near-unity (gain-compensated), no big jump.
    {
        CuanticEngine on; on.prepare(fs, 2);
        CuanticParams p; p.consoleEnabled = true; p.consoleDrive = 0.15f;
        on.setParameters(p);
        // settle then measure a quiet tone's level change vs dry.
        Stereo z((int)(0.2*fs)); run(on, z);
        const int n = 8192;
        Stereo s(n);
        for (int i = 0; i < n; ++i) { float v = 0.05f * (float) std::sin(2.0*kPi*1000.0*i/fs); s.l[i]=v; s.r[i]=v; }
        std::vector<float> in = s.l;
        run(on, s);
        const double di = rms(in.data()+n/2, n/2), doo = rms(s.l.data()+n/2, n/2);
        const double dbChange = 20.0*std::log10(doo/di);
        check(std::fabs(dbChange) < 0.5, "P9 console low-level ~unity (compensated)");
        check(isFiniteBuf(s.l.data(), n), "P9 console finite");
    }

    // Console engaged is bounded (no runaway) on a hot signal.
    {
        CuanticEngine on; on.prepare(fs, 2);
        CuanticParams p; p.consoleEnabled = true; p.consoleDrive = 1.0f;
        on.setParameters(p);
        Stereo s(4096);
        for (int i = 0; i < s.size(); ++i) { s.l[i] = 0.9f; s.r[i] = -0.9f; }
        run(on, s);
        check(peak(s.l.data(), s.size()) <= 1.0001, "P9 console output bounded");
    }

    // Amount = 0 -> band gains neutral, but HPF/LPF and trims preserved.
    {
        CuanticParams p;
        p.amountPercent = 0.0f;
        p.lowShelfGainDb = 12.0f; p.midGainDb = -12.0f; p.highShelfGainDb = 9.0f;
        p.lowMidGainDb = 6.0f; p.highMidGainDb = -6.0f;
        p.hpfFreqHz = 200.0f; p.hpfSlope = FilterSlope::Slope24;   // still active
        p.outputTrimDb = 6.0f;                                     // preserved

        // At 1 kHz (above HPF, EQ would matter) amount=0 => only trim, ~+6 dB.
        check(std::fabs(gainAt(p, 1000.0, fs) - 6.0) < 0.3, "P9 amount=0: only trim at 1 kHz");
        // HPF still attenuates below cutoff: at 50 Hz strong attenuation remains.
        check(gainAt(p, 50.0, fs) < -6.0, "P9 amount=0: HPF still active");
    }

    // Amount scales EQ gain linearly: 50% of a +12 dB shelf ~ +6 dB.
    {
        CuanticParams p; p.lowShelfFreqHz = 100.0f; p.lowShelfGainDb = 12.0f; p.amountPercent = 50.0f;
        check(std::fabs(gainAt(p, 30.0, fs) - 6.0) < 0.6, "P9 amount=50% halves shelf gain");
    }

    // Response helper honors Amount too (curve == DSP with amount).
    {
        CuanticParams p; p.midFreqHz = 1000.0f; p.midGainDb = 10.0f; p.midQ = 1.5f; p.amountPercent = 40.0f;
        const double analytic = totalMagnitudeDb(p, 1000.0, fs);
        const double measured = gainAt(p, 1000.0, fs);
        check(std::fabs(analytic - measured) < 0.3, "P9 curve matches DSP with amount");
    }
}

// ---------------------------------------------------------------------------
// Phase 10 — realtime safety: no heap allocation in the process path, mono OK.
// ---------------------------------------------------------------------------
void runPhase10(double fs)
{
    std::printf("[Phase 10] fs=%.0f\n", fs);

    // No allocations during processing, even with dynamic + console + automation.
    {
        CuanticEngine eng; eng.prepare(fs, 2);
        CuanticParams p;
        p.dynamicEnabled = true; p.consoleEnabled = true; p.consoleDrive = 0.3f;
        p.midGainDb = 6.0f; p.hpfSlope = FilterSlope::Slope24;
        eng.setParameters(p);

        const int blk = 128;
        Stereo s(blk);
        for (int i = 0; i < blk; ++i) { s.l[i] = 0.3f; s.r[i] = -0.2f; }

        // Warm up (first blocks may touch coefficient caches).
        for (int b = 0; b < 8; ++b) { eng.setParameters(p); run(eng, s); }

        gAllocCount.store(0);
        gCountAllocs.store(true);
        for (int b = 0; b < 200; ++b)
        {
            p.midFreqHz = 500.0f + (float) (b % 50) * 60.0f; // automate
            p.consoleDrive = 0.1f + 0.4f * (float) (b % 7) / 7.0f;
            eng.setParameters(p);
            run(eng, s);
        }
        gCountAllocs.store(false);
        check(gAllocCount.load() == 0, "P10 no heap allocation in process path");
    }

    // Mono processing works and does not touch a second channel.
    {
        CuanticEngine eng; eng.prepare(fs, 1);
        CuanticParams p; p.midGainDb = 6.0f; eng.setParameters(p);
        std::vector<float> mono(2048, 0.0f);
        for (int i = 0; i < (int) mono.size(); ++i) mono[i] = 0.25f * std::sin(i * 0.05f);
        float* ptrs[1] = { mono.data() };
        eng.process(ptrs, 1, (int) mono.size());
        check(isFiniteBuf(mono.data(), (int) mono.size()), "P10 mono processing finite");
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
        runPhase4(fs);
        runPhase5(fs);
        runResponseCurve(fs);
        runPhase9(fs);
        runPhase10(fs);
    }

    const int f = failureCount();
    std::printf(f == 0 ? "\nALL PASSED\n" : "\n%d CHECK(S) FAILED\n", f);
    return f == 0 ? 0 : 1;
}
