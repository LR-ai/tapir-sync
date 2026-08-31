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

} // namespace

int main()
{
    std::printf("Cuantic EQ DSP tests\n");

    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
        runPhase1(fs);

    const int f = failureCount();
    std::printf(f == 0 ? "\nALL PASSED\n" : "\n%d CHECK(S) FAILED\n", f);
    return f == 0 ? 0 : 1;
}
