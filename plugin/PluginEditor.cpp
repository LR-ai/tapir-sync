// Cuantic EQ — JUCE editor implementation.

#include "PluginEditor.h"
#include "CuanticParameters.h"

using namespace juce;
using namespace cuantic;

// ---------------------------------------------------------------------------
// Look and feel
// ---------------------------------------------------------------------------
CuanticLookAndFeel::CuanticLookAndFeel()
{
    setColour(ResizableWindow::backgroundColourId, Colour(0xff14171c));
    setColour(Slider::textBoxTextColourId,        Colour(0xffd7dde5));
    setColour(Slider::textBoxOutlineColourId,     Colour(0x00000000));
    setColour(Label::textColourId,                Colour(0xff9aa4b0));
    setColour(ComboBox::backgroundColourId,       Colour(0xff20242b));
    setColour(ComboBox::textColourId,             Colour(0xffd7dde5));
    setColour(ComboBox::outlineColourId,          Colour(0xff2b3038));
    setColour(ToggleButton::textColourId,         Colour(0xffd7dde5));
    setColour(ToggleButton::tickColourId,         Colour(0xff45c7b0));
    setColour(PopupMenu::backgroundColourId,      Colour(0xff20242b));
}

void CuanticLookAndFeel::drawRotarySlider(Graphics& g, int x, int y, int w, int h,
                                          float pos, float startAngle, float endAngle,
                                          Slider&)
{
    auto area = Rectangle<int>(x, y, w, h).toFloat().reduced(4.0f);
    const float radius = jmin(area.getWidth(), area.getHeight()) * 0.5f;
    const auto centre = area.getCentre();
    const float angle = startAngle + pos * (endAngle - startAngle);

    g.setColour(Colour(0xff20242b));
    g.fillEllipse(centre.x - radius, centre.y - radius, radius * 2, radius * 2);

    Path track;
    track.addCentredArc(centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f, startAngle, endAngle, true);
    g.setColour(Colour(0xff2b3038));
    g.strokePath(track, PathStrokeType(3.0f));

    Path value;
    value.addCentredArc(centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f, startAngle, angle, true);
    g.setColour(Colour(0xff45c7b0));
    g.strokePath(value, PathStrokeType(3.0f));

    Path pointer;
    pointer.startNewSubPath(centre.x, centre.y);
    pointer.lineTo(centre.x + (radius - 4.0f) * std::sin(angle),
                   centre.y - (radius - 4.0f) * std::cos(angle));
    g.setColour(Colour(0xffd7dde5));
    g.strokePath(pointer, PathStrokeType(2.0f));
}

// ---------------------------------------------------------------------------
// Meters
// ---------------------------------------------------------------------------
static float dbToNorm(float db, float minDb = -60.0f)
{
    return jlimit(0.0f, 1.0f, (db - minDb) / (0.0f - minDb));
}

void LevelMeter::paint(Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    g.setColour(Colour(0xff20242b));
    g.fillRoundedRectangle(area, 3.0f);

    const float db = level_ > 1e-6f ? Decibels::gainToDecibels(level_) : -100.0f;
    const float norm = dbToNorm(db);
    auto fill = area.reduced(2.0f);
    const float h = fill.getHeight() * norm;
    auto bar = fill.removeFromBottom(h);
    g.setColour(db > -1.0f ? Colour(0xffe06c5b) : Colour(0xff45c7b0));
    g.fillRoundedRectangle(bar, 2.0f);

    g.setColour(Colour(0xff5a636f));
    g.setFont(10.0f);
    g.drawText(label_, getLocalBounds().removeFromBottom(14), Justification::centred);
}

void ReductionMeter::paint(Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    g.setColour(Colour(0xff20242b));
    g.fillRoundedRectangle(area, 3.0f);

    const float norm = jlimit(0.0f, 1.0f, -redDb_ / 12.0f); // 0..-12 dB
    auto fill = area.reduced(2.0f);
    const float h = fill.getHeight() * norm;
    auto bar = fill.removeFromTop(h); // grows downward from top
    g.setColour(Colour(0xffd9a24b));
    g.fillRoundedRectangle(bar, 2.0f);

    g.setColour(Colour(0xff5a636f));
    g.setFont(10.0f);
    g.drawText("GR", getLocalBounds().removeFromBottom(14), Justification::centred);
}

// ---------------------------------------------------------------------------
// Editor
// ---------------------------------------------------------------------------
CuanticAudioProcessorEditor::Knob& CuanticAudioProcessorEditor::addKnob(const char* id, const String& name)
{
    auto k = std::make_unique<Knob>();
    k->slider.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
    k->slider.setTextBoxStyle(Slider::TextBoxBelow, false, 64, 16);
    k->slider.setLookAndFeel(&lnf_);
    addAndMakeVisible(k->slider);

    k->label.setText(name, dontSendNotification);
    k->label.setJustificationType(Justification::centred);
    k->label.setFont(Font(11.0f));
    addAndMakeVisible(k->label);

    k->att = std::make_unique<SliderAtt>(processor_.apvts, id, k->slider);
    Knob& ref = *k;
    knobs_.push_back(std::move(k));
    return ref;
}

CuanticAudioProcessorEditor::Choice& CuanticAudioProcessorEditor::addChoice(const char* id, const String& name,
                                                                            const StringArray& items)
{
    auto c = std::make_unique<Choice>();
    c->box.addItemList(items, 1);
    c->box.setJustificationType(Justification::centred);
    addAndMakeVisible(c->box);

    c->label.setText(name, dontSendNotification);
    c->label.setJustificationType(Justification::centred);
    c->label.setFont(Font(11.0f));
    addAndMakeVisible(c->label);

    c->att = std::make_unique<ComboAtt>(processor_.apvts, id, c->box);
    Choice& ref = *c;
    choices_.push_back(std::move(c));
    return ref;
}

CuanticAudioProcessorEditor::Toggle& CuanticAudioProcessorEditor::addToggle(const char* id, const String& name)
{
    auto t = std::make_unique<Toggle>();
    t->button.setButtonText(name);
    addAndMakeVisible(t->button);
    t->att = std::make_unique<ButtonAtt>(processor_.apvts, id, t->button);
    Toggle& ref = *t;
    toggles_.push_back(std::move(t));
    return ref;
}

CuanticAudioProcessorEditor::CuanticAudioProcessorEditor(CuanticAudioProcessor& p)
    : AudioProcessorEditor(&p), processor_(p), curve_(p)
{
    setLookAndFeel(&lnf_);
    addAndMakeVisible(curve_);

    inMeter_.setLabel("IN");
    outMeter_.setLabel("OUT");
    addAndMakeVisible(inMeter_);
    addAndMakeVisible(outMeter_);
    addAndMakeVisible(grMeter_);

    addAndMakeVisible(analyzerButton_);
    analyzerButton_.onClick = [this] { curve_.setAnalyzerEnabled(analyzerButton_.getToggleState()); };

    inputTrim_  = &addKnob(pid::inputTrim,  "In Trim");
    hpfFreq_    = &addKnob(pid::hpfFreq,    "HPF");
    hpfSlope_   = &addChoice(pid::hpfSlope, "HPF Slope", { "Off","12","24","36","48" });
    lsFreq_ = &addKnob(pid::lowShelfFreq, "LS Freq"); lsGain_ = &addKnob(pid::lowShelfGain, "LS Gain"); lsSlope_ = &addKnob(pid::lowShelfSlope, "LS Slope");
    lmFreq_ = &addKnob(pid::lowMidFreq, "LM Freq"); lmGain_ = &addKnob(pid::lowMidGain, "LM Gain"); lmQ_ = &addKnob(pid::lowMidQ, "LM Q");
    mFreq_  = &addKnob(pid::midFreq, "Mid Freq");   mGain_  = &addKnob(pid::midGain, "Mid Gain");   mQ_  = &addKnob(pid::midQ, "Mid Q");
    hmFreq_ = &addKnob(pid::highMidFreq, "HM Freq"); hmGain_ = &addKnob(pid::highMidGain, "HM Gain"); hmQ_ = &addKnob(pid::highMidQ, "HM Q");
    hsFreq_ = &addKnob(pid::highShelfFreq, "HS Freq"); hsGain_ = &addKnob(pid::highShelfGain, "HS Gain"); hsSlope_ = &addKnob(pid::highShelfSlope, "HS Slope");
    lpfFreq_  = &addKnob(pid::lpfFreq, "LPF");
    lpfSlope_ = &addChoice(pid::lpfSlope, "LPF Slope", { "Off","12","24","36","48" });

    dynOn_   = &addToggle(pid::dynamicEnabled, "Dynamic");
    dRange_  = &addKnob(pid::dynamicRange, "Range");
    dThresh_ = &addKnob(pid::dynamicThreshold, "Thresh");
    dAtk_    = &addKnob(pid::dynamicAttack, "Attack");
    dRel_    = &addKnob(pid::dynamicRelease, "Release");
    dKnee_   = &addKnob(pid::dynamicKnee, "Knee");
    detector_= &addChoice(pid::dynamicDetectorMode, "Detector", { "RMS","Peak" });

    console_ = &addToggle(pid::consoleEnabled, "Console");
    consoleDrive_ = &addKnob(pid::consoleDrive, "Drive");
    amount_  = &addKnob(pid::amount, "Amount");
    outputTrim_ = &addKnob(pid::outputTrim, "Out Trim");
    bypass_  = &addToggle(pid::globalBypass, "Bypass");

    setResizable(true, true);
    setResizeLimits(760, 460, 1600, 1000);
    setSize(960, 560);
    startTimerHz(30);
}

CuanticAudioProcessorEditor::~CuanticAudioProcessorEditor()
{
    stopTimer();
    for (auto& k : knobs_) k->slider.setLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

void CuanticAudioProcessorEditor::timerCallback()
{
    inMeter_.setLevel(processor_.getInputPeak());
    outMeter_.setLevel(processor_.getOutputPeak());
    grMeter_.setReductionDb(processor_.getReductionDb());
}

void CuanticAudioProcessorEditor::paint(Graphics& g)
{
    g.fillAll(Colour(0xff14171c));
    g.setColour(Colour(0xffd7dde5));
    g.setFont(Font(18.0f, Font::bold));
    g.drawText("CUANTIC EQ", 16, 8, 240, 22, Justification::left);
}

// Lay out a horizontal row of knobs across `area`.
static void layoutKnobRow(std::vector<CuanticAudioProcessorEditor::Knob*> ks, Rectangle<int> area)
{
    if (ks.empty()) return;
    const int cw = area.getWidth() / (int) ks.size();
    for (auto* k : ks)
    {
        auto cell = area.removeFromLeft(cw).reduced(3);
        k->label.setBounds(cell.removeFromTop(14));
        k->slider.setBounds(cell);
    }
}

void CuanticAudioProcessorEditor::resized()
{
    auto r = getLocalBounds().reduced(10);
    r.removeFromTop(28); // title

    // Meters column on the right.
    auto meterCol = r.removeFromRight(120);
    {
        auto m = meterCol.reduced(4);
        const int mw = 30, gap = 8;
        inMeter_.setBounds(m.removeFromLeft(mw)); m.removeFromLeft(gap);
        outMeter_.setBounds(m.removeFromLeft(mw)); m.removeFromLeft(gap);
        grMeter_.setBounds(m.removeFromLeft(mw));
    }

    // Response curve on top.
    curve_.setBounds(r.removeFromTop(jmax(180, r.getHeight() * 40 / 100)));
    r.removeFromTop(8);

    // Control rows.
    const int rowH = jmax(78, r.getHeight() / 3);

    // Row 1: HPF, shelves & bells, LPF.
    layoutKnobRow({ hpfFreq_, lsFreq_, lsGain_, lsSlope_, lmFreq_, lmGain_, lmQ_,
                    mFreq_, mGain_, mQ_, hmFreq_, hmGain_, hmQ_,
                    hsFreq_, hsGain_, hsSlope_, lpfFreq_ }, r.removeFromTop(rowH));

    // Row 2: dynamic band.
    auto row2 = r.removeFromTop(rowH);
    {
        auto togCell = row2.removeFromLeft(90).reduced(4);
        dynOn_->button.setBounds(togCell.removeFromTop(24));
        detector_->label.setBounds(togCell.removeFromTop(14));
        detector_->box.setBounds(togCell.removeFromTop(24));
        layoutKnobRow({ dRange_, dThresh_, dAtk_, dRel_, dKnee_ }, row2);
    }

    // Row 3: choices + console + global.
    auto row3 = r;
    {
        auto slopeCell = row3.removeFromLeft(110).reduced(4);
        hpfSlope_->label.setBounds(slopeCell.removeFromTop(14));
        hpfSlope_->box.setBounds(slopeCell.removeFromTop(24));
        lpfSlope_->label.setBounds(slopeCell.removeFromTop(14));
        lpfSlope_->box.setBounds(slopeCell.removeFromTop(24));

        auto togCol = row3.removeFromRight(100).reduced(4);
        console_->button.setBounds(togCol.removeFromTop(22));
        bypass_->button.setBounds(togCol.removeFromTop(22));
        analyzerButton_.setBounds(togCol.removeFromTop(22));

        layoutKnobRow({ inputTrim_, amount_, consoleDrive_, outputTrim_ }, row3);
    }
}
