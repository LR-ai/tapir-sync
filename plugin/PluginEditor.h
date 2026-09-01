// Cuantic EQ — JUCE editor. Original dark, resizable, legible layout.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include <vector>

#include "PluginProcessor.h"
#include "ResponseCurveComponent.h"

// Dark, flat, original look. No third-party assets.
class CuanticLookAndFeel : public juce::LookAndFeel_V4 {
public:
    CuanticLookAndFeel();
    void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h,
                          float pos, float startAngle, float endAngle,
                          juce::Slider&) override;
};

// A simple vertical level meter (0..1 magnitude, dBFS scale).
class LevelMeter : public juce::Component {
public:
    void setLevel(float linear) { level_ = linear; repaint(); }
    void paint(juce::Graphics&) override;
    void setLabel(juce::String s) { label_ = std::move(s); }
private:
    float level_ = 0.0f;
    juce::String label_;
};

// Gain-reduction meter (0..-12 dB, drawn downward).
class ReductionMeter : public juce::Component {
public:
    void setReductionDb(float db) { redDb_ = db; repaint(); }
    void paint(juce::Graphics&) override;
private:
    float redDb_ = 0.0f;
};

class CuanticAudioProcessorEditor : public juce::AudioProcessorEditor,
                                    private juce::Timer {
public:
    explicit CuanticAudioProcessorEditor(CuanticAudioProcessor&);
    ~CuanticAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

public:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct Knob {
        juce::Slider slider;
        juce::Label  label;
        std::unique_ptr<SliderAtt> att;
    };
    struct Choice {
        juce::ComboBox box;
        juce::Label    label;
        std::unique_ptr<ComboAtt> att;
    };
    struct Toggle {
        juce::ToggleButton button;
        std::unique_ptr<ButtonAtt> att;
    };

private:
    void timerCallback() override;

    Knob&   addKnob(const char* paramId, const juce::String& name);
    Choice& addChoice(const char* paramId, const juce::String& name,
                      const juce::StringArray& items);
    Toggle& addToggle(const char* paramId, const juce::String& name);

    CuanticAudioProcessor& processor_;
    CuanticLookAndFeel lnf_;

    ResponseCurveComponent curve_;

    std::vector<std::unique_ptr<Knob>>   knobs_;
    std::vector<std::unique_ptr<Choice>> choices_;
    std::vector<std::unique_ptr<Toggle>> toggles_;

    // Named references for layout.
    Knob *inputTrim_=nullptr, *outputTrim_=nullptr, *amount_=nullptr;
    Knob *hpfFreq_=nullptr, *lpfFreq_=nullptr;
    Knob *lsFreq_=nullptr, *lsGain_=nullptr, *lsSlope_=nullptr;
    Knob *lmFreq_=nullptr, *lmGain_=nullptr, *lmQ_=nullptr;
    Knob *mFreq_=nullptr,  *mGain_=nullptr,  *mQ_=nullptr;
    Knob *hmFreq_=nullptr, *hmGain_=nullptr, *hmQ_=nullptr;
    Knob *hsFreq_=nullptr, *hsGain_=nullptr, *hsSlope_=nullptr;
    Knob *dRange_=nullptr, *dThresh_=nullptr, *dAtk_=nullptr, *dRel_=nullptr, *dKnee_=nullptr;
    Knob *consoleDrive_=nullptr;
    Choice *hpfSlope_=nullptr, *lpfSlope_=nullptr, *detector_=nullptr;
    Toggle *dynOn_=nullptr, *console_=nullptr, *bypass_=nullptr;

    LevelMeter inMeter_, outMeter_;
    ReductionMeter grMeter_;

    juce::ToggleButton analyzerButton_ { "Analyzer" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CuanticAudioProcessorEditor)
};
