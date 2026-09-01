#include "ResponseCurveComponent.h"
#include "PluginProcessor.h"
#include "CuanticResponse.h"
#include "CuanticParameters.h"

using namespace juce;
using namespace cuantic;

ResponseCurveComponent::ResponseCurveComponent(CuanticAudioProcessor& p)
    : processor_(p)
{
    nodes_ = {
        { pid::hpfFreq,      nullptr,            nullptr,        nullptr,             pid::hpfSlope, Colour(0xff7f8794), "HPF" },
        { pid::lowShelfFreq, pid::lowShelfGain,  nullptr,        pid::lowShelfSlope,  nullptr,       Colour(0xff5b8def), "LS" },
        { pid::lowMidFreq,   pid::lowMidGain,    pid::lowMidQ,   nullptr,             nullptr,       Colour(0xff45c7b0), "LM" },
        { pid::midFreq,      pid::midGain,       pid::midQ,      nullptr,             nullptr,       Colour(0xffe0b23c), "M" },
        { pid::highMidFreq,  pid::highMidGain,   pid::highMidQ,  nullptr,             nullptr,       Colour(0xffe07b4f), "HM" },
        { pid::highShelfFreq,pid::highShelfGain, nullptr,        pid::highShelfSlope, nullptr,       Colour(0xffc06cd0), "HS" },
        { pid::lpfFreq,      nullptr,            nullptr,        nullptr,             pid::lpfSlope, Colour(0xff7f8794), "LPF" },
    };
    startTimerHz(30);
}

ResponseCurveComponent::~ResponseCurveComponent() { stopTimer(); }

void ResponseCurveComponent::timerCallback()
{
    if (analyzerEnabled_)
        updateAnalyzer();
    repaint();
}

void ResponseCurveComponent::updateAnalyzer()
{
    auto& tap = processor_.getSpectrumTap();
    if (! tap.readInto(fftBuffer_.data()))
        return;

    window_.multiplyWithWindowingTable(fftBuffer_.data(), (size_t) SpectrumTap::kSize);
    fft_.performFrequencyOnlyForwardTransform(fftBuffer_.data());

    const double fs = processor_.getActiveSampleRate() > 0 ? processor_.getActiveSampleRate() : 48000.0;
    const int numBins = SpectrumTap::kSize / 2;
    const float minDb = -100.0f, maxDb = 0.0f;

    for (int i = 0; i < kScopeSize; ++i)
    {
        // Log-frequency mapping across the display width.
        const float xnorm = (float) i / (float) (kScopeSize - 1);
        const float hz = kMinFreq * std::pow(kMaxFreq / kMinFreq, xnorm);
        int bin = (int) std::round(hz * (double) SpectrumTap::kSize / fs);
        bin = jlimit(1, numBins - 1, bin);

        const float mag = fftBuffer_[(size_t) bin] / (float) SpectrumTap::kSize;
        const float db  = Decibels::gainToDecibels(mag, minDb);
        const float target = jlimit(0.0f, 1.0f, (db - minDb) / (maxDb - minDb));
        // Ballistics: quick rise, slower fall.
        scope_[(size_t) i] = target > scope_[(size_t) i]
            ? target : scope_[(size_t) i] + (target - scope_[(size_t) i]) * 0.4f;
    }
}

void ResponseCurveComponent::drawAnalyzer(Graphics& g, Rectangle<float> a)
{
    Path p;
    p.startNewSubPath(a.getX(), a.getBottom());
    for (int i = 0; i < kScopeSize; ++i)
    {
        const float x = a.getX() + (float) i / (float) (kScopeSize - 1) * a.getWidth();
        const float y = a.getBottom() - scope_[(size_t) i] * a.getHeight();
        p.lineTo(x, y);
    }
    p.lineTo(a.getRight(), a.getBottom());
    p.closeSubPath();
    g.setColour(Colour(0x223f8ed0));
    g.fillPath(p);
    g.setColour(Colour(0x553f8ed0));
    g.strokePath(p, PathStrokeType(1.0f));
}

float ResponseCurveComponent::readParam(const char* id) const
{
    return processor_.apvts.getRawParameterValue(id)->load();
}

void ResponseCurveComponent::writeParam(const char* id, float realValue)
{
    if (auto* prm = processor_.apvts.getParameter(id))
        prm->setValueNotifyingHost(prm->convertTo0to1(realValue));
}

float ResponseCurveComponent::freqToX(float hz, Rectangle<float> a) const
{
    const float norm = std::log(hz / kMinFreq) / std::log(kMaxFreq / kMinFreq);
    return a.getX() + norm * a.getWidth();
}
float ResponseCurveComponent::dbToY(float db, Rectangle<float> a) const
{
    const float norm = (db + kMaxDb) / (2.0f * kMaxDb);
    return a.getBottom() - norm * a.getHeight();
}
float ResponseCurveComponent::xToFreq(float x, Rectangle<float> a) const
{
    const float norm = jlimit(0.0f, 1.0f, (x - a.getX()) / a.getWidth());
    return kMinFreq * std::pow(kMaxFreq / kMinFreq, norm);
}
float ResponseCurveComponent::yToDb(float y, Rectangle<float> a) const
{
    const float norm = jlimit(0.0f, 1.0f, (a.getBottom() - y) / a.getHeight());
    return norm * 2.0f * kMaxDb - kMaxDb;
}

Point<float> ResponseCurveComponent::nodePos(const Node& n, Rectangle<float> a) const
{
    const float x = freqToX(jlimit(kMinFreq, kMaxFreq, readParam(n.freqId)), a);
    const float y = n.gainId ? dbToY(readParam(n.gainId), a) : dbToY(0.0f, a);
    return { x, y };
}

int ResponseCurveComponent::findNodeAt(Point<float> pt) const
{
    const auto a = plotArea();
    int best = -1; float bestD = 18.0f; // hit radius (px)
    for (int i = 0; i < (int) nodes_.size(); ++i)
    {
        const float d = nodePos(nodes_[i], a).getDistanceFrom(pt);
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}

void ResponseCurveComponent::drawGrid(Graphics& g, Rectangle<float> a)
{
    g.setColour(Colour(0xff20242b));
    g.fillRoundedRectangle(a, 6.0f);

    const float freqs[] = { 30, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
    g.setFont(11.0f);
    for (float f : freqs)
    {
        if (f < kMinFreq || f > kMaxFreq) continue;
        const float x = freqToX(f, a);
        g.setColour(Colour(0xff2b3038));
        g.drawVerticalLine((int) x, a.getY(), a.getBottom());
        g.setColour(Colour(0xff5a636f));
        const String lbl = f >= 1000 ? String(f / 1000, 0) + "k" : String((int) f);
        g.drawText(lbl, (int) x - 14, (int) a.getBottom() - 16, 28, 14, Justification::centred);
    }
    for (int db = -12; db <= 12; db += 6)
    {
        const float y = dbToY((float) db, a);
        g.setColour(db == 0 ? Colour(0xff3a414b) : Colour(0xff272c33));
        g.drawHorizontalLine((int) y, a.getX(), a.getRight());
        g.setColour(Colour(0xff5a636f));
        g.drawText(String(db > 0 ? "+" : "") + String(db),
                   (int) a.getX() + 3, (int) y - 7, 26, 14, Justification::left);
    }
}

void ResponseCurveComponent::paint(Graphics& g)
{
    auto area = plotArea();
    drawGrid(g, area);

    if (analyzerEnabled_)
        drawAnalyzer(g, area);

    const auto params = processor_.snapshotParams();
    const double fs = processor_.getActiveSampleRate() > 0 ? processor_.getActiveSampleRate() : 48000.0;

    Path curve;
    const int n = jmax(2, (int) area.getWidth());
    for (int i = 0; i < n; ++i)
    {
        const float xnorm = (float) i / (float) (n - 1);
        const float hz = kMinFreq * std::pow(kMaxFreq / kMinFreq, xnorm);
        const double db = totalMagnitudeDb(params, hz, fs);
        const float x = area.getX() + xnorm * area.getWidth();
        const float y = dbToY(jlimit(-kMaxDb, kMaxDb, (float) db), area);
        if (i == 0) curve.startNewSubPath(x, y);
        else        curve.lineTo(x, y);
    }

    Path fill = curve;
    fill.lineTo(area.getRight(), dbToY(0.0f, area));
    fill.lineTo(area.getX(), dbToY(0.0f, area));
    fill.closeSubPath();
    g.setColour(Colour(0x2245c7b0));
    g.fillPath(fill);
    g.setColour(Colour(0xff45c7b0));
    g.strokePath(curve, PathStrokeType(2.0f));

    // Nodes.
    for (int i = 0; i < (int) nodes_.size(); ++i)
    {
        const auto& nd = nodes_[i];
        const auto pos = nodePos(nd, area);
        const float r = (i == hoverNode_ || i == draggingNode_) ? 8.0f : 6.0f;
        g.setColour(nd.colour.withAlpha(0.9f));
        g.fillEllipse(pos.x - r, pos.y - r, r * 2, r * 2);
        g.setColour(Colour(0xff14171c));
        g.drawEllipse(pos.x - r, pos.y - r, r * 2, r * 2, 1.5f);
        g.setColour(Colours::white.withAlpha(0.85f));
        g.setFont(9.0f);
        g.drawText(nd.label, (int) pos.x - 12, (int) pos.y - 20, 24, 12, Justification::centred);
    }
}

void ResponseCurveComponent::mouseMove(const MouseEvent& e)
{
    const int h = findNodeAt(e.position);
    if (h != hoverNode_) { hoverNode_ = h; repaint(); }
    setMouseCursor(h >= 0 ? MouseCursor::DraggingHandCursor : MouseCursor::NormalCursor);
}

void ResponseCurveComponent::mouseDown(const MouseEvent& e)
{
    draggingNode_ = findNodeAt(e.position);
}

void ResponseCurveComponent::mouseDrag(const MouseEvent& e)
{
    if (draggingNode_ < 0) return;
    const auto a = plotArea();
    const auto& nd = nodes_[(size_t) draggingNode_];
    writeParam(nd.freqId, xToFreq(e.position.x, a));
    if (nd.gainId)
        writeParam(nd.gainId, jlimit(-kMaxDb, kMaxDb, yToDb(e.position.y, a)));
    repaint();
}

void ResponseCurveComponent::mouseUp(const MouseEvent&) { draggingNode_ = -1; }

void ResponseCurveComponent::mouseDoubleClick(const MouseEvent& e)
{
    const int i = findNodeAt(e.position);
    if (i < 0) return;
    const auto& nd = nodes_[(size_t) i];
    if (nd.gainId) writeParam(nd.gainId, 0.0f); // reset gain flat
}

void ResponseCurveComponent::mouseWheelMove(const MouseEvent& e, const MouseWheelDetails& w)
{
    int i = findNodeAt(e.position);
    if (i < 0) i = draggingNode_;
    if (i < 0) return;
    const auto& nd = nodes_[(size_t) i];
    const float delta = w.deltaY;

    if (nd.qId)                       // bell Q (log-ish, multiplicative)
    {
        const float q = readParam(nd.qId);
        writeParam(nd.qId, jlimit(0.25f, 16.0f, q * (1.0f + delta * 0.5f)));
    }
    else if (nd.slopeId)              // shelf slope S (0.1..1.0)
    {
        const float s = readParam(nd.slopeId);
        writeParam(nd.slopeId, jlimit(0.1f, 1.0f, s + delta * 0.2f));
    }
    else if (nd.choiceSlopeId)        // HPF/LPF slope choice (0..4)
    {
        const int cur = (int) readParam(nd.choiceSlopeId);
        const int nxt = jlimit(0, 4, cur + (delta > 0 ? 1 : -1));
        writeParam(nd.choiceSlopeId, (float) nxt);
    }
    repaint();
}
