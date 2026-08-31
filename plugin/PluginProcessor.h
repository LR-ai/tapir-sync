// Cuantic EQ — JUCE AudioProcessor wrapper around the JUCE-free DSP core.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>

#include "CuanticEngine.h"
#include "CuanticParameters.h"
#include "SpectrumTap.h"

class CuanticAudioProcessor : public juce::AudioProcessor {
public:
    CuanticAudioProcessor();
    ~CuanticAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Cuantic EQ"; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int sizeInBytes) override;

    // --- Shared parameter tree + metering, read by the editor ---
    juce::AudioProcessorValueTreeState apvts;

    float getReductionDb() const noexcept { return engine_.getDynamicReductionDb(); }
    float getInputPeak()   const noexcept { return inputPeak_.load(std::memory_order_relaxed); }
    float getOutputPeak()  const noexcept { return outputPeak_.load(std::memory_order_relaxed); }
    double getActiveSampleRate() const noexcept { return engine_.getSampleRate(); }

    // Build a CuanticParams snapshot from the current APVTS values (also used by
    // the editor to draw a response curve from the exact same settings as DSP).
    cuantic::CuanticParams snapshotParams() const;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    SpectrumTap& getSpectrumTap() noexcept { return spectrum_; }

private:
    cuantic::CuanticEngine engine_;
    SpectrumTap spectrum_;

    std::atomic<float> inputPeak_  { 0.0f };
    std::atomic<float> outputPeak_ { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CuanticAudioProcessor)
};
