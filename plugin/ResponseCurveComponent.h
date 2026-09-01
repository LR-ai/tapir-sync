// Cuantic EQ — EQ response display (20 Hz..20 kHz log, -18..+18 dB).
//
// Dark grid + the total static response curve, computed from the same
// coefficient design as the DSP (dsp/CuanticResponse.h), plus interactive nodes:
//   * Bell / shelf nodes: drag X = frequency, drag Y = gain; wheel = Q (bells)
//     or shelf slope (shelves); double-click = reset gain to 0 dB.
//   * HPF / LPF nodes: drag X = cutoff; wheel = slope (Off..48 dB/oct).

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <vector>

#include "SpectrumTap.h"

class CuanticAudioProcessor;

class ResponseCurveComponent : public juce::Component,
                               private juce::Timer {
public:
    explicit ResponseCurveComponent(CuanticAudioProcessor&);
    ~ResponseCurveComponent() override;

    void paint(juce::Graphics&) override;

    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    static constexpr float kMinFreq = 20.0f;
    static constexpr float kMaxFreq = 20000.0f;
    static constexpr float kMaxDb   = 18.0f;

    void setAnalyzerEnabled(bool on) { analyzerEnabled_ = on; repaint(); }
    bool isAnalyzerEnabled() const { return analyzerEnabled_; }

private:
    void timerCallback() override;
    void updateAnalyzer();
    void drawAnalyzer(juce::Graphics&, juce::Rectangle<float> area);

    float freqToX(float hz, juce::Rectangle<float> area) const;
    float dbToY(float db, juce::Rectangle<float> area) const;
    float xToFreq(float x, juce::Rectangle<float> area) const;
    float yToDb(float y, juce::Rectangle<float> area) const;

    void drawGrid(juce::Graphics&, juce::Rectangle<float> area);
    juce::Rectangle<float> plotArea() const { return getLocalBounds().toFloat().reduced(2.0f); }

    // Node descriptor — parameter ids drive everything (nullptr = not present).
    struct Node {
        const char* freqId  = nullptr;
        const char* gainId  = nullptr;   // bells & shelves
        const char* qId     = nullptr;   // bells
        const char* slopeId = nullptr;   // shelves (float S)
        const char* choiceSlopeId = nullptr; // HPF/LPF (choice)
        juce::Colour colour;
        juce::String label;
    };
    std::vector<Node> nodes_;

    int findNodeAt(juce::Point<float>) const;
    float readParam(const char* id) const;
    void  writeParam(const char* id, float realValue);
    juce::Point<float> nodePos(const Node&, juce::Rectangle<float> area) const;

    int draggingNode_ = -1;
    int hoverNode_ = -1;

    // --- Analyzer (FFT runs here, on the UI thread) ---
    bool analyzerEnabled_ = false;
    juce::dsp::FFT fft_ { SpectrumTap::kOrder };
    juce::dsp::WindowingFunction<float> window_
        { (size_t) SpectrumTap::kSize, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, (size_t) SpectrumTap::kSize * 2> fftBuffer_ {};
    static constexpr int kScopeSize = 256;
    std::array<float, kScopeSize> scope_ {};   // normalized 0..1 (1 = top)

    CuanticAudioProcessor& processor_;
};
