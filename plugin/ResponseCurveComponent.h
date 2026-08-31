// Cuantic EQ — EQ response display (20 Hz..20 kHz log, -18..+18 dB).
//
// Phase 6: dark grid + the total static response curve, computed from the same
// coefficient design as the DSP (see dsp/CuanticResponse.h). Phase 7 adds
// draggable band nodes and HPF/LPF handles.

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

class CuanticAudioProcessor;

class ResponseCurveComponent : public juce::Component,
                               private juce::Timer {
public:
    explicit ResponseCurveComponent(CuanticAudioProcessor&);
    ~ResponseCurveComponent() override;

    void paint(juce::Graphics&) override;

    static constexpr float kMinFreq = 20.0f;
    static constexpr float kMaxFreq = 20000.0f;
    static constexpr float kMaxDb   = 18.0f;

private:
    void timerCallback() override;

    // Map helpers between value and pixel space.
    float freqToX(float hz, juce::Rectangle<float> area) const;
    float dbToY(float db, juce::Rectangle<float> area) const;

    void drawGrid(juce::Graphics&, juce::Rectangle<float> area);

    CuanticAudioProcessor& processor_;
};
