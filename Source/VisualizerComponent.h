#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "AbletonLookAndFeel.h"
#include <array>

namespace slatedsp
{

class VisualizerComponent : public juce::Component, private juce::Timer
{
public:
    explicit VisualizerComponent(SlateSmartCompAudioProcessor& proc);
    ~VisualizerComponent() override = default;

    void paint(juce::Graphics& g) override;
    void timerCallback() override;

private:
    SlateSmartCompAudioProcessor& processor;

    std::array<float, SpectralBalancer4Band::kNumDisplayBins> inBinsDb {};
    std::array<float, SpectralBalancer4Band::kNumDisplayBins> outBinsDb {};
    std::array<float, 128> grHistoryDb {};
    int grWriteIdx = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VisualizerComponent)
};

} // namespace slatedsp
