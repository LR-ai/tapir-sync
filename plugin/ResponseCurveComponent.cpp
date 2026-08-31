#include "ResponseCurveComponent.h"
#include "PluginProcessor.h"
#include "CuanticResponse.h"

ResponseCurveComponent::ResponseCurveComponent(CuanticAudioProcessor& p)
    : processor_(p)
{
    startTimerHz(30);
}

ResponseCurveComponent::~ResponseCurveComponent() { stopTimer(); }

void ResponseCurveComponent::timerCallback() { repaint(); }

float ResponseCurveComponent::freqToX(float hz, juce::Rectangle<float> a) const
{
    const float norm = std::log(hz / kMinFreq) / std::log(kMaxFreq / kMinFreq);
    return a.getX() + norm * a.getWidth();
}

float ResponseCurveComponent::dbToY(float db, juce::Rectangle<float> a) const
{
    const float norm = (db + kMaxDb) / (2.0f * kMaxDb); // 0 at -kMaxDb, 1 at +kMaxDb
    return a.getBottom() - norm * a.getHeight();
}

void ResponseCurveComponent::drawGrid(juce::Graphics& g, juce::Rectangle<float> a)
{
    g.setColour(juce::Colour(0xff20242b));
    g.fillRoundedRectangle(a, 6.0f);

    // Frequency grid lines.
    const float freqs[] = { 30, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
    g.setFont(11.0f);
    for (float f : freqs)
    {
        if (f < kMinFreq || f > kMaxFreq) continue;
        const float x = freqToX(f, a);
        g.setColour(juce::Colour(0xff2b3038));
        g.drawVerticalLine((int) x, a.getY(), a.getBottom());
        g.setColour(juce::Colour(0xff5a636f));
        const juce::String lbl = f >= 1000 ? juce::String(f / 1000, 0) + "k" : juce::String((int) f);
        g.drawText(lbl, (int) x - 14, (int) a.getBottom() - 16, 28, 14, juce::Justification::centred);
    }

    // dB grid lines.
    for (int db = -12; db <= 12; db += 6)
    {
        const float y = dbToY((float) db, a);
        g.setColour(db == 0 ? juce::Colour(0xff3a414b) : juce::Colour(0xff272c33));
        g.drawHorizontalLine((int) y, a.getX(), a.getRight());
        g.setColour(juce::Colour(0xff5a636f));
        g.drawText(juce::String(db > 0 ? "+" : "") + juce::String(db),
                   (int) a.getX() + 3, (int) y - 7, 26, 14, juce::Justification::left);
    }
}

void ResponseCurveComponent::paint(juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced(2.0f);
    drawGrid(g, area);

    const auto params = processor_.snapshotParams();
    const double fs = processor_.getActiveSampleRate() > 0 ? processor_.getActiveSampleRate() : 48000.0;

    juce::Path curve;
    const int n = juce::jmax(2, (int) area.getWidth());
    for (int i = 0; i < n; ++i)
    {
        const float xnorm = (float) i / (float) (n - 1);
        const float hz = kMinFreq * std::pow(kMaxFreq / kMinFreq, xnorm);
        const double db = cuantic::totalMagnitudeDb(params, hz, fs);
        const float x = area.getX() + xnorm * area.getWidth();
        const float y = dbToY(juce::jlimit(-kMaxDb, kMaxDb, (float) db), area);
        if (i == 0) curve.startNewSubPath(x, y);
        else        curve.lineTo(x, y);
    }

    // Fill under the curve, then stroke it.
    juce::Path fill = curve;
    fill.lineTo(area.getRight(), dbToY(0.0f, area));
    fill.lineTo(area.getX(), dbToY(0.0f, area));
    fill.closeSubPath();
    g.setColour(juce::Colour(0x2245c7b0));
    g.fillPath(fill);

    g.setColour(juce::Colour(0xff45c7b0));
    g.strokePath(curve, juce::PathStrokeType(2.0f));
}
