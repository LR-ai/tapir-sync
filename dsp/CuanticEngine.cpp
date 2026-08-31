// Cuantic EQ — DSP engine implementation.

#include "CuanticEngine.h"

#include <cmath>

namespace cuantic {

static constexpr double kSmoothSeconds     = 0.02; // trims / bypass ramp
static constexpr double kParamSmoothSeconds = 0.03; // EQ param glide
static constexpr double kSlopeXfadeSeconds  = 0.02; // HPF/LPF slope crossfade

float CuanticEngine::dbToGain(float db) noexcept
{
    return std::pow(10.0f, db * 0.05f);
}

double CuanticEngine::butterworthQ(int k, int nSections) noexcept
{
    const int M = 2 * nSections;
    const double theta = M_PI * (2.0 * k + 1.0) / (2.0 * M);
    const double c = std::cos(theta);
    return 1.0 / (2.0 * (c > 1e-9 ? c : 1e-9));
}

// One-pole step of a smoothed value toward target; snaps when close. Returns
// true while still moving.
static inline bool stepToward(float& cur, float target, float alpha) noexcept
{
    cur += (target - cur) * alpha;
    if (std::fabs(target - cur) <= 1.0e-4f * std::fabs(target) + 1.0e-6f)
    {
        cur = target;
        return false;
    }
    return true;
}

void CuanticEngine::snapSmoothToTarget() noexcept
{
    const CuanticParams& p = params_;
    SmoothParams& s = smoothed_;
    s.hpfFreq = p.hpfFreqHz;   s.lpfFreq = p.lpfFreqHz;
    s.lowShelfFreq = p.lowShelfFreqHz; s.lowShelfGain = p.lowShelfGainDb; s.lowShelfSlope = p.lowShelfSlope;
    s.lowMidFreq = p.lowMidFreqHz; s.lowMidGain = p.lowMidGainDb; s.lowMidQ = p.lowMidQ;
    s.midFreq = p.midFreqHz; s.midGain = p.midGainDb; s.midQ = p.midQ;
    s.highMidFreq = p.highMidFreqHz; s.highMidGain = p.highMidGainDb; s.highMidQ = p.highMidQ;
    s.highShelfFreq = p.highShelfFreqHz; s.highShelfGain = p.highShelfGainDb; s.highShelfSlope = p.highShelfSlope;
    s.amount = p.amountPercent * 0.01f;
    s.consoleDrive = p.consoleEnabled ? p.consoleDrive : 0.0f;
}

bool CuanticEngine::advanceSmooth() noexcept
{
    const CuanticParams& p = params_;
    SmoothParams& s = smoothed_;
    const float a = smoothAlpha_;
    bool m = false;
    m |= stepToward(s.hpfFreq, p.hpfFreqHz, a);
    m |= stepToward(s.lpfFreq, p.lpfFreqHz, a);
    m |= stepToward(s.lowShelfFreq, p.lowShelfFreqHz, a);
    m |= stepToward(s.lowShelfGain, p.lowShelfGainDb, a);
    m |= stepToward(s.lowShelfSlope, p.lowShelfSlope, a);
    m |= stepToward(s.lowMidFreq, p.lowMidFreqHz, a);
    m |= stepToward(s.lowMidGain, p.lowMidGainDb, a);
    m |= stepToward(s.lowMidQ, p.lowMidQ, a);
    m |= stepToward(s.midFreq, p.midFreqHz, a);
    m |= stepToward(s.midGain, p.midGainDb, a);
    m |= stepToward(s.midQ, p.midQ, a);
    m |= stepToward(s.highMidFreq, p.highMidFreqHz, a);
    m |= stepToward(s.highMidGain, p.highMidGainDb, a);
    m |= stepToward(s.highMidQ, p.highMidQ, a);
    m |= stepToward(s.highShelfFreq, p.highShelfFreqHz, a);
    m |= stepToward(s.highShelfGain, p.highShelfGainDb, a);
    m |= stepToward(s.highShelfSlope, p.highShelfSlope, a);
    m |= stepToward(s.amount, p.amountPercent * 0.01f, a);
    m |= stepToward(s.consoleDrive, p.consoleEnabled ? p.consoleDrive : 0.0f, a);
    return m;
}

void CuanticEngine::designHpfBank(int bank, int sections, float freq) noexcept
{
    for (int k = 0; k < sections; ++k)
    {
        const BiquadCoeffs c = coeff::highPass(freq, butterworthQ(k, sections), sampleRate_);
        for (auto& ch : channels_) ch.hpf[bank][k].setCoeffs(c);
    }
}

void CuanticEngine::designLpfBank(int bank, int sections, float freq) noexcept
{
    for (int k = 0; k < sections; ++k)
    {
        const BiquadCoeffs c = coeff::lowPass(freq, butterworthQ(k, sections), sampleRate_);
        for (auto& ch : channels_) ch.lpf[bank][k].setCoeffs(c);
    }
}

void CuanticEngine::recomputeBandCoeffs() noexcept
{
    const SmoothParams& s = smoothed_;
    const float amt = s.amount;   // Amount macro scales band gains (dB * amount).

    // Shelves / bells.
    {
        const BiquadCoeffs c = coeff::lowShelf(s.lowShelfFreq, s.lowShelfSlope, s.lowShelfGain * amt, sampleRate_);
        for (auto& ch : channels_) ch.lowShelf.setCoeffs(c);
    }
    {
        const BiquadCoeffs c = coeff::bell(s.lowMidFreq, s.lowMidQ, s.lowMidGain * amt, sampleRate_);
        for (auto& ch : channels_) ch.lowMid.setCoeffs(c);
    }
    {
        const BiquadCoeffs c = coeff::bell(s.midFreq, s.midQ, s.midGain * amt, sampleRate_);
        for (auto& ch : channels_) ch.mid.setCoeffs(c);
    }
    designHighMid();   // includes Amount scaling + dynamic reduction (0 if disabled)
    {
        const BiquadCoeffs c = coeff::highShelf(s.highShelfFreq, s.highShelfSlope, s.highShelfGain * amt, sampleRate_);
        for (auto& ch : channels_) ch.highShelf.setCoeffs(c);
    }

    // Console (per-block, gain-compensated). Effective drive = drive * amount.
    consoleDriveEff_ = s.consoleDrive * amt;
    consoleOn_ = consoleDriveEff_ > 1.0e-5f;
    consoleG_  = 1.0f + consoleDriveEff_ * 2.0f;
    // Detector band-pass tracks the high-mid frequency / Q.
    {
        const BiquadCoeffs d = coeff::bandPass(s.highMidFreq, s.highMidQ, sampleRate_);
        for (auto& ch : channels_) ch.hmDetect.setCoeffs(d);
    }

    // HPF/LPF cur (and incoming, during a transition) banks track smoothed freq.
    designHpfBank(hpfState_.curBank, hpfState_.curSections, s.hpfFreq);
    if (hpfState_.xfadeCountdown > 0)
        designHpfBank(1 - hpfState_.curBank, hpfState_.incSections, s.hpfFreq);

    designLpfBank(lpfState_.curBank, lpfState_.curSections, s.lpfFreq);
    if (lpfState_.xfadeCountdown > 0)
        designLpfBank(1 - lpfState_.curBank, lpfState_.incSections, s.lpfFreq);
}

void CuanticEngine::updateDetectorTimes() noexcept
{
    const double atkSamp = params_.dynamicAttackMs  * 0.001 * sampleRate_;
    const double relSamp = params_.dynamicReleaseMs * 0.001 * sampleRate_;
    attackCoef_  = atkSamp > 0.0 ? (float) std::exp(-1.0 / atkSamp) : 0.0f;
    releaseCoef_ = relSamp > 0.0 ? (float) std::exp(-1.0 / relSamp) : 0.0f;
}

void CuanticEngine::designHighMid() noexcept
{
    // Effective gain = (static gain * Amount) + dynamic reduction (<= 0). When
    // dynamic is disabled, dynReductionDb_ is held at 0 so this is a static bell.
    const float effGain = smoothed_.highMidGain * smoothed_.amount + dynReductionDb_;
    const BiquadCoeffs c = coeff::bell(smoothed_.highMidFreq, smoothed_.highMidQ, effGain, sampleRate_);
    for (auto& ch : channels_) ch.highMid.setCoeffs(c);
}

void CuanticEngine::updateDynamicReduction() noexcept
{
    if (! params_.dynamicEnabled)
    {
        dynReductionDb_ = 0.0f;
        uiReductionDb_.store(0.0f, std::memory_order_relaxed);
        return;
    }

    // Envelope amplitude from the detector state.
    const float ampl = (params_.dynamicDetectorMode == DetectorMode::RMS)
                     ? std::sqrt(detState_ > 0.0f ? detState_ : 0.0f)
                     : detState_;
    const float levelDb = 20.0f * std::log10(ampl > 1.0e-9f ? ampl : 1.0e-9f);

    const float thr  = params_.dynamicThresholdDb;
    const float knee = params_.dynamicKneeDb;
    const float over = levelDb - thr;

    // Soft-knee limiter gain computer (infinite ratio above the knee), then
    // clamp the reduction to the configured max range (range is <= 0).
    float gc;
    if (knee > 0.0f && over > -knee * 0.5f && over < knee * 0.5f)
    {
        const float x = over + knee * 0.5f;
        gc = -(x * x) / (2.0f * knee);
    }
    else if (over > 0.0f)
        gc = -over;
    else
        gc = 0.0f;

    const float range = params_.dynamicRangeDb * smoothed_.amount; // Amount scales range
    dynReductionDb_ = gc < range ? range : gc;   // clamp to max reduction
    uiReductionDb_.store(dynReductionDb_, std::memory_order_relaxed);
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

    // One-pole coefficient for a control-block-rate glide.
    const double tauBlocks = (kParamSmoothSeconds * sampleRate_) / (double) kControlBlock;
    smoothAlpha_ = tauBlocks > 0.0 ? (float) (1.0 - std::exp(-1.0 / tauBlocks)) : 1.0f;

    detState_ = 0.0f;
    dynReductionDb_ = 0.0f;
    uiReductionDb_.store(0.0f, std::memory_order_relaxed);
    updateDetectorTimes();

    for (auto& ch : channels_) ch.resetAll();

    hpfState_ = CascadeState{};
    lpfState_ = CascadeState{};
    hpfState_.curSections = slopeToSections(params_.hpfSlope);
    lpfState_.curSections = slopeToSections(params_.lpfSlope);

    snapSmoothToTarget();
    recomputeBandCoeffs();
    smoothing_ = false;
}

void CuanticEngine::reset() noexcept
{
    inputTrimGain_.setCurrentAndTarget(dbToGain(params_.inputTrimDb));
    outputTrimGain_.setCurrentAndTarget(dbToGain(params_.outputTrimDb));
    bypassMix_.setCurrentAndTarget(params_.globalBypass ? 0.0f : 1.0f);
    for (auto& ch : channels_) ch.resetAll();
    hpfState_.xfadeCountdown = 0;
    lpfState_.xfadeCountdown = 0;
}

void CuanticEngine::startSlopeTransitionsIfNeeded(const CuanticParams& prev) noexcept
{
    const int xfade = (int) (kSlopeXfadeSeconds * sampleRate_);
    const int ramp = xfade > 1 ? xfade : 1;

    // HPF
    {
        const int want = slopeToSections(params_.hpfSlope);
        const int heading = hpfState_.xfadeCountdown > 0 ? hpfState_.incSections : hpfState_.curSections;
        if (want != heading)
        {
            // If mid-transition, finalize the current crossfade first.
            if (hpfState_.xfadeCountdown > 0)
            {
                hpfState_.curBank     = 1 - hpfState_.curBank;
                hpfState_.curSections = hpfState_.incSections;
                hpfState_.xfadeCountdown = 0;
            }
            const int incBank = 1 - hpfState_.curBank;
            for (auto& ch : channels_) for (auto& b : ch.hpf[incBank]) b.reset();
            hpfState_.incSections = want;
            designHpfBank(incBank, want, smoothed_.hpfFreq);
            hpfState_.xfadeTotal = ramp;
            hpfState_.xfadeCountdown = ramp;
        }
    }
    // LPF
    {
        const int want = slopeToSections(params_.lpfSlope);
        const int heading = lpfState_.xfadeCountdown > 0 ? lpfState_.incSections : lpfState_.curSections;
        if (want != heading)
        {
            if (lpfState_.xfadeCountdown > 0)
            {
                lpfState_.curBank     = 1 - lpfState_.curBank;
                lpfState_.curSections = lpfState_.incSections;
                lpfState_.xfadeCountdown = 0;
            }
            const int incBank = 1 - lpfState_.curBank;
            for (auto& ch : channels_) for (auto& b : ch.lpf[incBank]) b.reset();
            lpfState_.incSections = want;
            designLpfBank(incBank, want, smoothed_.lpfFreq);
            lpfState_.xfadeTotal = ramp;
            lpfState_.xfadeCountdown = ramp;
        }
    }
    (void) prev;
}

void CuanticEngine::setParameters(const CuanticParams& p) noexcept
{
    const CuanticParams prev = params_;
    params_ = p;
    inputTrimGain_.setTarget(dbToGain(p.inputTrimDb));
    outputTrimGain_.setTarget(dbToGain(p.outputTrimDb));
    bypassMix_.setTarget(p.globalBypass ? 0.0f : 1.0f);

    if (p.dynamicAttackMs != prev.dynamicAttackMs || p.dynamicReleaseMs != prev.dynamicReleaseMs)
        updateDetectorTimes();
    if (p.dynamicDetectorMode != prev.dynamicDetectorMode)
        detState_ = 0.0f;   // envelope domain (|x| vs x^2) changed — restart clean

    startSlopeTransitionsIfNeeded(prev);
    smoothing_ = true;   // re-track smoothed EQ params over the next blocks
}

void CuanticEngine::process(float* const* channels, int numChannels, int numSamples) noexcept
{
    if (! prepared_ || numChannels <= 0 || numSamples <= 0)
        return;

    const int nch = numChannels < numChannels_ ? numChannels : numChannels_;

    const bool dyn = params_.dynamicEnabled;

    int start = 0;
    while (start < numSamples)
    {
        // --- control-block boundary: update dynamic reduction + coefficients ---
        updateDynamicReduction();       // envelope (from previous block) -> reduction
        if (smoothing_ || dyn)
        {
            const bool moving = smoothing_ ? advanceSmooth() : false;
            if (smoothing_)
                recomputeBandCoeffs();   // includes designHighMid() with reduction
            else
                designHighMid();         // dynamic-only: retrack effective gain
            if (smoothing_ && ! moving && dynReductionDb_ == 0.0f
                && hpfState_.xfadeCountdown <= 0 && lpfState_.xfadeCountdown <= 0)
                smoothing_ = false;
        }

        const int end = (start + kControlBlock < numSamples) ? start + kControlBlock : numSamples;

        for (int n = start; n < end; ++n)
        {
            const float inG  = inputTrimGain_.getNext();
            const float outG = outputTrimGain_.getNext();
            const float mix  = bypassMix_.getNext();

            const float tHpf = hpfState_.xfadeCountdown > 0
                ? 1.0f - (float) hpfState_.xfadeCountdown / (float) hpfState_.xfadeTotal : 1.0f;
            const float tLpf = lpfState_.xfadeCountdown > 0
                ? 1.0f - (float) lpfState_.xfadeCountdown / (float) lpfState_.xfadeTotal : 1.0f;
            const bool hpfXf = hpfState_.xfadeCountdown > 0;
            const bool lpfXf = lpfState_.xfadeCountdown > 0;

            // --- Stage A: chain up to and including the Mid bell (pre-high-mid) ---
            float preHM[kMaxChannels];
            float detCombined = 0.0f;

            for (int ch = 0; ch < nch; ++ch)
            {
                ChannelStrip& s = channels_[ch];
                float wet = channels[ch][n] * inG;

                const int cb = hpfState_.curBank;
                float outCur = wet;
                for (int k = 0; k < hpfState_.curSections; ++k)
                    outCur = s.hpf[cb][k].processSample(outCur);
                if (hpfXf)
                {
                    float outInc = wet;
                    for (int k = 0; k < hpfState_.incSections; ++k)
                        outInc = s.hpf[1 - cb][k].processSample(outInc);
                    wet = outCur + (outInc - outCur) * tHpf;
                }
                else
                    wet = outCur;

                wet = s.lowShelf.processSample(wet);
                wet = s.lowMid.processSample(wet);
                wet = s.mid.processSample(wet);
                preHM[ch] = wet;

                // Band-limited detector (always runs so it stays warm; only used
                // when dynamic is enabled). Linked across channels (max).
                const float bp = s.hmDetect.processSample(wet);
                const float rect = (params_.dynamicDetectorMode == DetectorMode::RMS)
                                 ? bp * bp : std::fabs(bp);
                if (rect > detCombined) detCombined = rect;
            }

            // Update the shared detector envelope (attack when rising, else release).
            {
                const float c = detCombined > detState_ ? attackCoef_ : releaseCoef_;
                detState_ = detCombined + c * (detState_ - detCombined);
            }

            // --- Stage B: high-mid bell -> high shelf -> LPF -> out -> bypass ---
            for (int ch = 0; ch < nch; ++ch)
            {
                ChannelStrip& s = channels_[ch];
                const float dry = channels[ch][n];
                float wet = s.highMid.processSample(preHM[ch]);
                wet = s.highShelf.processSample(wet);

                const int cb = lpfState_.curBank;
                float outCur = wet;
                for (int k = 0; k < lpfState_.curSections; ++k)
                    outCur = s.lpf[cb][k].processSample(outCur);
                if (lpfXf)
                {
                    float outInc = wet;
                    for (int k = 0; k < lpfState_.incSections; ++k)
                        outInc = s.lpf[1 - cb][k].processSample(outInc);
                    wet = outCur + (outInc - outCur) * tLpf;
                }
                else
                    wet = outCur;

                // Console: gentle gain-compensated tanh, blended by drive so
                // drive->0 (and disabled) is exactly transparent.
                if (consoleOn_)
                {
                    const float sat = std::tanh(consoleG_ * wet) / consoleG_;
                    wet += consoleDriveEff_ * (sat - wet);
                }

                wet *= outG;
                channels[ch][n] = dry + (wet - dry) * mix;
            }

            if (hpfXf && --hpfState_.xfadeCountdown <= 0)
            {
                hpfState_.curBank     = 1 - hpfState_.curBank;
                hpfState_.curSections = hpfState_.incSections;
            }
            if (lpfXf && --lpfState_.xfadeCountdown <= 0)
            {
                lpfState_.curBank     = 1 - lpfState_.curBank;
                lpfState_.curSections = lpfState_.incSections;
            }
        }

        start = end;
    }
}

} // namespace cuantic
