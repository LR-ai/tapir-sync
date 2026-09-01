// Cuantic EQ — shared parameter definitions (JUCE-free).
//
// Single source of truth for parameter IDs, ranges and defaults. Both the
// pure-C++ DSP core and the JUCE wrapper (which builds the APVTS from this
// table) include this header, so the two can never drift apart.
//
// IDs are exactly as specified in the product spec and MUST NOT change once
// released — they are the persisted state keys.

#pragma once

#include <cstdint>

namespace cuantic {

// ---------------------------------------------------------------------------
// Enumerated parameter types
// ---------------------------------------------------------------------------

// HPF / LPF slope selection. Off = filter disabled. The others map to a number
// of cascaded 2nd-order biquad sections (12 dB/oct per section).
enum class FilterSlope : int32_t {
    Off = 0,
    Slope12,   // 1 biquad
    Slope24,   // 2 biquads
    Slope36,   // 3 biquads
    Slope48,   // 4 biquads
    Count
};

// Number of cascaded biquad sections for a given slope (0 == disabled).
constexpr int slopeToSections(FilterSlope s) noexcept
{
    switch (s)
    {
        case FilterSlope::Slope12: return 1;
        case FilterSlope::Slope24: return 2;
        case FilterSlope::Slope36: return 3;
        case FilterSlope::Slope48: return 4;
        default:                   return 0;
    }
}

// Maximum cascade depth for any HPF/LPF (48 dB/oct).
constexpr int kMaxFilterSections = 4;

// Dynamic-band detector.
enum class DetectorMode : int32_t {
    RMS = 0,
    Peak,
    Count
};

// ---------------------------------------------------------------------------
// Parameter IDs (persisted state keys — do not change)
// ---------------------------------------------------------------------------
namespace pid {
    constexpr const char* inputTrim           = "inputTrim";

    constexpr const char* hpfFreq             = "hpfFreq";
    constexpr const char* hpfSlope            = "hpfSlope";

    constexpr const char* lowShelfFreq        = "lowShelfFreq";
    constexpr const char* lowShelfGain        = "lowShelfGain";
    constexpr const char* lowShelfSlope       = "lowShelfSlope";

    constexpr const char* lowMidFreq          = "lowMidFreq";
    constexpr const char* lowMidGain          = "lowMidGain";
    constexpr const char* lowMidQ             = "lowMidQ";

    constexpr const char* midFreq             = "midFreq";
    constexpr const char* midGain             = "midGain";
    constexpr const char* midQ                = "midQ";

    constexpr const char* highMidFreq         = "highMidFreq";
    constexpr const char* highMidGain         = "highMidGain";
    constexpr const char* highMidQ            = "highMidQ";

    constexpr const char* dynamicEnabled      = "dynamicEnabled";
    constexpr const char* dynamicRange        = "dynamicRange";
    constexpr const char* dynamicThreshold    = "dynamicThreshold";
    constexpr const char* dynamicAttack       = "dynamicAttack";
    constexpr const char* dynamicRelease      = "dynamicRelease";
    constexpr const char* dynamicKnee         = "dynamicKnee";
    constexpr const char* dynamicDetectorMode = "dynamicDetectorMode";

    constexpr const char* highShelfFreq       = "highShelfFreq";
    constexpr const char* highShelfGain       = "highShelfGain";
    constexpr const char* highShelfSlope      = "highShelfSlope";

    constexpr const char* lpfFreq             = "lpfFreq";
    constexpr const char* lpfSlope            = "lpfSlope";

    constexpr const char* consoleEnabled      = "consoleEnabled";
    constexpr const char* consoleDrive        = "consoleDrive";

    constexpr const char* amount              = "amount";
    constexpr const char* outputTrim          = "outputTrim";
    constexpr const char* globalBypass        = "globalBypass";
} // namespace pid

// ---------------------------------------------------------------------------
// Ranges / defaults (single source of truth)
//
// skew < 0 marks a logarithmic (frequency) range; the JUCE layer converts this
// to a NormalisableRange skew. Linear ranges use skew == 1.
// ---------------------------------------------------------------------------
struct FloatRange {
    float min;
    float max;
    float def;
    float skew;   // 1.0 == linear, <0 == logarithmic (see freqSkew())
};

// Marker for "this range is a log frequency mapping".
constexpr float kLogFreq = -1.0f;

namespace range {
    // Trims
    constexpr FloatRange inputTrim        { -24.0f,   24.0f,       0.0f, 1.0f };
    constexpr FloatRange outputTrim       { -24.0f,   24.0f,       0.0f, 1.0f };

    // HPF
    constexpr FloatRange hpfFreq          {  20.0f,  500.0f,      20.0f, kLogFreq };

    // Low shelf
    constexpr FloatRange lowShelfFreq     {  20.0f,  500.0f,     100.0f, kLogFreq };
    constexpr FloatRange lowShelfGain     { -18.0f,   18.0f,       0.0f, 1.0f };
    constexpr FloatRange lowShelfSlope    {   0.1f,    1.0f,       0.7f, 1.0f };

    // Low-mid bell
    constexpr FloatRange lowMidFreq       {  80.0f, 2000.0f,     250.0f, kLogFreq };
    constexpr FloatRange lowMidGain       { -18.0f,   18.0f,       0.0f, 1.0f };
    constexpr FloatRange lowMidQ          {  0.25f,   16.0f,       0.8f, kLogFreq };

    // Mid bell
    constexpr FloatRange midFreq          { 200.0f, 5000.0f,    1000.0f, kLogFreq };
    constexpr FloatRange midGain          { -18.0f,   18.0f,       0.0f, 1.0f };
    constexpr FloatRange midQ             {  0.25f,   16.0f,       1.0f, kLogFreq };

    // High-mid bell / dynamic
    constexpr FloatRange highMidFreq      {1000.0f,12000.0f,    3500.0f, kLogFreq };
    constexpr FloatRange highMidGain      { -18.0f,   18.0f,       0.0f, 1.0f };
    constexpr FloatRange highMidQ         {  0.25f,   16.0f,       1.2f, kLogFreq };

    constexpr FloatRange dynamicRange     { -12.0f,    0.0f,      -6.0f, 1.0f };
    constexpr FloatRange dynamicThreshold { -60.0f,    0.0f,     -24.0f, 1.0f };
    constexpr FloatRange dynamicAttack    {   0.5f,  100.0f,      10.0f, kLogFreq };
    constexpr FloatRange dynamicRelease   {  10.0f,  500.0f,     120.0f, kLogFreq };
    constexpr FloatRange dynamicKnee      {   0.0f,   12.0f,       6.0f, 1.0f };

    // High shelf / air
    constexpr FloatRange highShelfFreq    {2000.0f,20000.0f,   10000.0f, kLogFreq };
    constexpr FloatRange highShelfGain    { -18.0f,   18.0f,       0.0f, 1.0f };
    constexpr FloatRange highShelfSlope   {   0.1f,    1.0f,       0.7f, 1.0f };

    // LPF
    constexpr FloatRange lpfFreq          {1000.0f,22000.0f,   20000.0f, kLogFreq };

    // Console
    constexpr FloatRange consoleDrive     {   0.0f,    1.0f,      0.15f, 1.0f };

    // Amount
    constexpr FloatRange amount           {   0.0f,  100.0f,     100.0f, 1.0f };
} // namespace range

// Defaults for enum / bool parameters.
constexpr FilterSlope  kDefaultHpfSlope       = FilterSlope::Off;
constexpr FilterSlope  kDefaultLpfSlope       = FilterSlope::Off;
constexpr DetectorMode kDefaultDetectorMode   = DetectorMode::RMS;
constexpr bool         kDefaultDynamicEnabled = false;
constexpr bool         kDefaultConsoleEnabled = false;
constexpr bool         kDefaultGlobalBypass   = false;

// ---------------------------------------------------------------------------
// CuanticParams — plain snapshot of all parameter *target* values.
//
// The JUCE layer fills this from the APVTS once per block; the DSP engine reads
// it and smooths internally. No JUCE types here so the core stays portable and
// unit-testable.
// ---------------------------------------------------------------------------
struct CuanticParams {
    float inputTrimDb   = range::inputTrim.def;

    float hpfFreqHz     = range::hpfFreq.def;
    FilterSlope hpfSlope = kDefaultHpfSlope;

    float lowShelfFreqHz  = range::lowShelfFreq.def;
    float lowShelfGainDb  = range::lowShelfGain.def;
    float lowShelfSlope   = range::lowShelfSlope.def;

    float lowMidFreqHz  = range::lowMidFreq.def;
    float lowMidGainDb   = range::lowMidGain.def;
    float lowMidQ        = range::lowMidQ.def;

    float midFreqHz     = range::midFreq.def;
    float midGainDb      = range::midGain.def;
    float midQ           = range::midQ.def;

    float highMidFreqHz = range::highMidFreq.def;
    float highMidGainDb  = range::highMidGain.def;
    float highMidQ       = range::highMidQ.def;

    bool  dynamicEnabled     = kDefaultDynamicEnabled;
    float dynamicRangeDb     = range::dynamicRange.def;
    float dynamicThresholdDb = range::dynamicThreshold.def;
    float dynamicAttackMs    = range::dynamicAttack.def;
    float dynamicReleaseMs   = range::dynamicRelease.def;
    float dynamicKneeDb      = range::dynamicKnee.def;
    DetectorMode dynamicDetectorMode = kDefaultDetectorMode;

    float highShelfFreqHz = range::highShelfFreq.def;
    float highShelfGainDb  = range::highShelfGain.def;
    float highShelfSlope   = range::highShelfSlope.def;

    float lpfFreqHz     = range::lpfFreq.def;
    FilterSlope lpfSlope = kDefaultLpfSlope;

    bool  consoleEnabled = kDefaultConsoleEnabled;
    float consoleDrive   = range::consoleDrive.def;

    float amountPercent = range::amount.def;
    float outputTrimDb  = range::outputTrim.def;
    bool  globalBypass  = kDefaultGlobalBypass;
};

} // namespace cuantic
