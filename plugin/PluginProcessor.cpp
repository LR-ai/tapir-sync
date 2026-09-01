// Cuantic EQ — JUCE AudioProcessor implementation.

#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace cuantic;
namespace {

// Build a JUCE NormalisableRange from a shared FloatRange. Log ranges (skew<0)
// map geometrically about their geometric centre.
juce::NormalisableRange<float> makeRange(const FloatRange& r)
{
    juce::NormalisableRange<float> nr(r.min, r.max);
    if (r.skew < 0.0f) // logarithmic
        nr.setSkewForCentre(std::sqrt(r.min * r.max));
    return nr;
}

juce::AudioParameterFloatAttributes dbAttr()
{
    return juce::AudioParameterFloatAttributes().withLabel("dB");
}
juce::AudioParameterFloatAttributes hzAttr()
{
    return juce::AudioParameterFloatAttributes().withLabel("Hz");
}

} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout CuanticAudioProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    auto pidv = [] (const char* id) { return ParameterID(id, 1); };

    auto addF = [&] (const char* id, const char* name, const FloatRange& r,
                     AudioParameterFloatAttributes attr = {})
    {
        layout.add(std::make_unique<AudioParameterFloat>(pidv(id), name, makeRange(r), r.def, attr));
    };

    addF(pid::inputTrim, "Input Trim", range::inputTrim, dbAttr());

    addF(pid::hpfFreq, "HPF Freq", range::hpfFreq, hzAttr());
    layout.add(std::make_unique<AudioParameterChoice>(pidv(pid::hpfSlope), "HPF Slope",
        StringArray{ "Off", "12 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct" }, 0));

    addF(pid::lowShelfFreq, "Low Shelf Freq", range::lowShelfFreq, hzAttr());
    addF(pid::lowShelfGain, "Low Shelf Gain", range::lowShelfGain, dbAttr());
    addF(pid::lowShelfSlope, "Low Shelf Slope", range::lowShelfSlope);

    addF(pid::lowMidFreq, "Low-Mid Freq", range::lowMidFreq, hzAttr());
    addF(pid::lowMidGain, "Low-Mid Gain", range::lowMidGain, dbAttr());
    addF(pid::lowMidQ, "Low-Mid Q", range::lowMidQ);

    addF(pid::midFreq, "Mid Freq", range::midFreq, hzAttr());
    addF(pid::midGain, "Mid Gain", range::midGain, dbAttr());
    addF(pid::midQ, "Mid Q", range::midQ);

    addF(pid::highMidFreq, "High-Mid Freq", range::highMidFreq, hzAttr());
    addF(pid::highMidGain, "High-Mid Gain", range::highMidGain, dbAttr());
    addF(pid::highMidQ, "High-Mid Q", range::highMidQ);

    layout.add(std::make_unique<AudioParameterBool>(pidv(pid::dynamicEnabled), "Dynamic On", false));
    addF(pid::dynamicRange, "Dynamic Range", range::dynamicRange, dbAttr());
    addF(pid::dynamicThreshold, "Dynamic Threshold", range::dynamicThreshold, dbAttr());
    addF(pid::dynamicAttack, "Dynamic Attack", range::dynamicAttack,
         AudioParameterFloatAttributes().withLabel("ms"));
    addF(pid::dynamicRelease, "Dynamic Release", range::dynamicRelease,
         AudioParameterFloatAttributes().withLabel("ms"));
    addF(pid::dynamicKnee, "Dynamic Knee", range::dynamicKnee, dbAttr());
    layout.add(std::make_unique<AudioParameterChoice>(pidv(pid::dynamicDetectorMode), "Detector",
        StringArray{ "RMS", "Peak" }, 0));

    addF(pid::highShelfFreq, "High Shelf Freq", range::highShelfFreq, hzAttr());
    addF(pid::highShelfGain, "High Shelf Gain", range::highShelfGain, dbAttr());
    addF(pid::highShelfSlope, "High Shelf Slope", range::highShelfSlope);

    addF(pid::lpfFreq, "LPF Freq", range::lpfFreq, hzAttr());
    layout.add(std::make_unique<AudioParameterChoice>(pidv(pid::lpfSlope), "LPF Slope",
        StringArray{ "Off", "12 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct" }, 0));

    layout.add(std::make_unique<AudioParameterBool>(pidv(pid::consoleEnabled), "Console", false));
    addF(pid::consoleDrive, "Console Drive", range::consoleDrive);

    addF(pid::amount, "Amount", range::amount,
         AudioParameterFloatAttributes().withLabel("%"));
    addF(pid::outputTrim, "Output Trim", range::outputTrim, dbAttr());
    layout.add(std::make_unique<AudioParameterBool>(pidv(pid::globalBypass), "Bypass", false));

    return layout;
}

CuanticAudioProcessor::CuanticAudioProcessor()
    : AudioProcessor(BusesProperties()
        .withInput("Input",   juce::AudioChannelSet::stereo(), true)
        .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "CUANTIC", createLayout())
{
}

static FilterSlope slopeFromIndex(int i)
{
    switch (i) { case 1: return FilterSlope::Slope12; case 2: return FilterSlope::Slope24;
                 case 3: return FilterSlope::Slope36; case 4: return FilterSlope::Slope48;
                 default: return FilterSlope::Off; }
}

cuantic::CuanticParams CuanticAudioProcessor::snapshotParams() const
{
    auto f = [this] (const char* id) { return apvts.getRawParameterValue(id)->load(); };
    auto i = [this] (const char* id) { return (int) apvts.getRawParameterValue(id)->load(); };

    CuanticParams p;
    p.inputTrimDb = f(pid::inputTrim);

    p.hpfFreqHz = f(pid::hpfFreq);
    p.hpfSlope  = slopeFromIndex(i(pid::hpfSlope));

    p.lowShelfFreqHz = f(pid::lowShelfFreq);
    p.lowShelfGainDb = f(pid::lowShelfGain);
    p.lowShelfSlope  = f(pid::lowShelfSlope);

    p.lowMidFreqHz = f(pid::lowMidFreq);
    p.lowMidGainDb = f(pid::lowMidGain);
    p.lowMidQ      = f(pid::lowMidQ);

    p.midFreqHz = f(pid::midFreq);
    p.midGainDb = f(pid::midGain);
    p.midQ      = f(pid::midQ);

    p.highMidFreqHz = f(pid::highMidFreq);
    p.highMidGainDb = f(pid::highMidGain);
    p.highMidQ      = f(pid::highMidQ);

    p.dynamicEnabled     = i(pid::dynamicEnabled) != 0;
    p.dynamicRangeDb     = f(pid::dynamicRange);
    p.dynamicThresholdDb = f(pid::dynamicThreshold);
    p.dynamicAttackMs    = f(pid::dynamicAttack);
    p.dynamicReleaseMs   = f(pid::dynamicRelease);
    p.dynamicKneeDb      = f(pid::dynamicKnee);
    p.dynamicDetectorMode = i(pid::dynamicDetectorMode) == 1 ? DetectorMode::Peak : DetectorMode::RMS;

    p.highShelfFreqHz = f(pid::highShelfFreq);
    p.highShelfGainDb = f(pid::highShelfGain);
    p.highShelfSlope  = f(pid::highShelfSlope);

    p.lpfFreqHz = f(pid::lpfFreq);
    p.lpfSlope  = slopeFromIndex(i(pid::lpfSlope));

    p.consoleEnabled = i(pid::consoleEnabled) != 0;
    p.consoleDrive   = f(pid::consoleDrive);

    p.amountPercent = f(pid::amount);
    p.outputTrimDb  = f(pid::outputTrim);
    p.globalBypass  = i(pid::globalBypass) != 0;
    return p;
}

void CuanticAudioProcessor::prepareToPlay(double sampleRate, int)
{
    engine_.prepare(sampleRate, getTotalNumInputChannels() >= 2 ? 2 : 1);
    engine_.setParameters(snapshotParams());
    inputPeak_.store(0.0f); outputPeak_.store(0.0f);
}

bool CuanticAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void CuanticAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();

    // Input peak.
    float inPk = 0.0f;
    for (int ch = 0; ch < numCh; ++ch)
        inPk = juce::jmax(inPk, buffer.getMagnitude(ch, 0, numSamples));
    inputPeak_.store(inPk, std::memory_order_relaxed);

    engine_.setParameters(snapshotParams());

    float* chans[cuantic::CuanticEngine::kMaxChannels] = { nullptr, nullptr };
    const int useCh = juce::jmin(numCh, (int) cuantic::CuanticEngine::kMaxChannels);
    for (int ch = 0; ch < useCh; ++ch)
        chans[ch] = buffer.getWritePointer(ch);
    engine_.process(chans, useCh, numSamples);

    // Duplicate to any extra channels (defensive; layouts limited to mono/stereo).
    for (int ch = useCh; ch < numCh; ++ch)
        buffer.copyFrom(ch, 0, buffer, 0, 0, numSamples);

    float outPk = 0.0f;
    for (int ch = 0; ch < numCh; ++ch)
        outPk = juce::jmax(outPk, buffer.getMagnitude(ch, 0, numSamples));
    outputPeak_.store(outPk, std::memory_order_relaxed);

    // Feed the post-EQ spectrum tap with a mono downmix (cheap; no FFT here).
    if (numCh >= 2)
    {
        const float* l = buffer.getReadPointer(0);
        const float* r = buffer.getReadPointer(1);
        for (int i = 0; i < numSamples; ++i)
            spectrum_.pushSample(0.5f * (l[i] + r[i]));
    }
    else if (numCh == 1)
    {
        const float* m = buffer.getReadPointer(0);
        for (int i = 0; i < numSamples; ++i)
            spectrum_.pushSample(m[i]);
    }
}

juce::AudioProcessorEditor* CuanticAudioProcessor::createEditor()
{
    return new CuanticAudioProcessorEditor(*this);
}

void CuanticAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void CuanticAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(apvts.state.getType()))
            apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new CuanticAudioProcessor();
}
