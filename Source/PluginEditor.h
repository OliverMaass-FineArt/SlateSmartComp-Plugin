#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "VisualizerComponent.h"
#include "AbletonLookAndFeel.h"
#include <array>
#include <memory>

class SlateSmartCompAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SlateSmartCompAudioProcessorEditor(SlateSmartCompAudioProcessor&);
    ~SlateSmartCompAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void timerCallback() override;

private:
    SlateSmartCompAudioProcessor& processor;
    slatedsp::AbletonLookAndFeel lookAndFeel;
    slatedsp::VisualizerComponent visualizer;

    juce::ComboBox modeBox, profileBox, oversamplingBox;
    juce::TextButton bypassBtn { "Bypass" }, deltaBtn { "Delta" };

    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeAtt, profileAtt, osAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAtt, deltaAtt;

    struct KnobSlot
    {
        juce::Slider slider;
        juce::Label label;
        juce::TextButton lockBtn { "Auto" };
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sliderAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> lockAtt;
    };

    std::array<KnobSlot, 12> knobs;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SlateSmartCompAudioProcessorEditor)
};
