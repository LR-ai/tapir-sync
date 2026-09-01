// Tiny header-only test helpers for the Cuantic DSP core (no framework dep).

#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace cuantictest {

inline int& failureCount()
{
    static int f = 0;
    return f;
}

inline void check(bool cond, const std::string& what)
{
    if (cond)
        std::printf("  ok   : %s\n", what.c_str());
    else
    {
        std::printf("  FAIL : %s\n", what.c_str());
        ++failureCount();
    }
}

inline bool approx(double a, double b, double eps = 1e-6)
{
    return std::fabs(a - b) <= eps;
}

inline bool isFiniteBuf(const float* x, int n)
{
    for (int i = 0; i < n; ++i)
        if (! std::isfinite(x[i]))
            return false;
    return true;
}

// Peak absolute value.
inline double peak(const float* x, int n)
{
    double m = 0.0;
    for (int i = 0; i < n; ++i)
        m = std::fmax(m, std::fabs((double) x[i]));
    return m;
}

// RMS of a buffer.
inline double rms(const float* x, int n)
{
    double s = 0.0;
    for (int i = 0; i < n; ++i)
        s += (double) x[i] * (double) x[i];
    return std::sqrt(s / (double) (n > 0 ? n : 1));
}

// Max absolute difference between two buffers.
inline double maxAbsDiff(const float* a, const float* b, int n)
{
    double m = 0.0;
    for (int i = 0; i < n; ++i)
        m = std::fmax(m, std::fabs((double) a[i] - (double) b[i]));
    return m;
}

} // namespace cuantictest
