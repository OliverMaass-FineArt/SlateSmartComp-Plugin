#include "VisualizerComponent.h"
#include <algorithm>

namespace slatedsp
{

VisualizerComponent::VisualizerComponent(SlateSmartCompAudioProcessor& proc)
    : processor(proc)
{
    inBinsDb.fill(-72.0f);
    outBinsDb.fill(-72.0f);
    grHistoryDb.fill(0.0f);
    startTimerHz(60);
}

void VisualizerComponent::timerCallback()
{
    processor.getSpectralBalancer().computeDisplaySpectrum(inBinsDb, outBinsDb);
    grHistoryDb[static_cast<size_t>(grWriteIdx)] = processor.uiGainReductionDb.load();
    grWriteIdx = (grWriteIdx + 1) % static_cast<int>(grHistoryDb.size());
    repaint();
}

void VisualizerComponent::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const float w = bounds.getWidth();
    const float h = bounds.getHeight();

    // Oscilloscope well
    g.setColour(juce::Colour(AbletonLookAndFeel::kBgWell));
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(juce::Colour(AbletonLookAndFeel::kBorderHair));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);

    // Log-frequency grid lines (50, 120, 500, 1k, 5k, 12k)
    g.setColour(juce::Colour(0xff23252a));
    for (float hz : { 50.0f, 120.0f, 500.0f, 1000.0f, 5000.0f, 12000.0f })
    {
        const float norm = std::log10(hz / 20.0f) / 3.0f;
        const float x = bounds.getX() + norm * w;
        g.drawVerticalLine(static_cast<int>(x), bounds.getY() + 6.0f, bounds.getBottom() - 6.0f);
    }

    // 1. Input Spectrum Curve (subtle cyan ghost)
    juce::Path inPath;
    juce::Path outPath;
    juce::Path attenFill;

    for (int i = 0; i < SpectralBalancer4Band::kNumDisplayBins; ++i)
    {
        const float x = bounds.getX() + (static_cast<float>(i) / static_cast<float>(SpectralBalancer4Band::kNumDisplayBins - 1)) * w;
        const float yIn = juce::jmap(inBinsDb[static_cast<size_t>(i)], -72.0f, 0.0f, bounds.getBottom() - 8.0f, bounds.getY() + 12.0f);
        const float yOut = juce::jmap(outBinsDb[static_cast<size_t>(i)], -72.0f, 0.0f, bounds.getBottom() - 8.0f, bounds.getY() + 12.0f);

        if (i == 0)
        {
            inPath.startNewSubPath(x, yIn);
            outPath.startNewSubPath(x, yOut);
        }
        else
        {
            inPath.lineTo(x, yIn);
            outPath.lineTo(x, yOut);
        }
    }

    g.setColour(juce::Colour(AbletonLookAndFeel::kCyanAccent).withAlpha(0.28f));
    g.strokePath(inPath, juce::PathStrokeType(1.4f));

    g.setColour(juce::Colour(AbletonLookAndFeel::kCyanAccent));
    g.strokePath(outPath, juce::PathStrokeType(2.0f));

    // 2. Real-time Gain Reduction Trace (warm amber from top down)
    juce::Path grPath;
    juce::Path grFill;
    const int nHist = static_cast<int>(grHistoryDb.size());
    for (int i = 0; i < nHist; ++i)
    {
        const int idx = (grWriteIdx + i) % nHist;
        const float x = bounds.getX() + (static_cast<float>(i) / static_cast<float>(nHist - 1)) * w;
        const float gr = std::clamp(grHistoryDb[static_cast<size_t>(idx)], -24.0f, 0.0f);
        const float y = juce::jmap(gr, 0.0f, -24.0f, bounds.getY() + 8.0f, bounds.getY() + h * 0.55f);

        if (i == 0)
        {
            grPath.startNewSubPath(x, y);
            grFill.startNewSubPath(x, bounds.getY() + 8.0f);
            grFill.lineTo(x, y);
        }
        else
        {
            grPath.lineTo(x, y);
            grFill.lineTo(x, y);
        }
    }
    grFill.lineTo(bounds.getRight(), bounds.getY() + 8.0f);
    grFill.closeSubPath();

    g.setColour(juce::Colour(AbletonLookAndFeel::kAmberAccent).withAlpha(0.16f));
    g.fillPath(grFill);
    g.setColour(juce::Colour(AbletonLookAndFeel::kAmberAccent));
    g.strokePath(grPath, juce::PathStrokeType(2.0f));

    // Readout overlay
    g.setColour(juce::Colour(AbletonLookAndFeel::kTextPrimary));
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    const auto grText = "GR " + juce::String(processor.uiGainReductionDb.load(), 1) + " dB   |   "
                      + "LUFS " + juce::String(processor.uiShortTermLufs.load(), 1) + "   |   "
                      + "CREST " + juce::String(processor.uiCrestFactorDb.load(), 1) + " dB";
    g.drawText(grText, bounds.reduced(12.0f, 8.0f), juce::Justification::topRight);
}

} // namespace slatedsp
