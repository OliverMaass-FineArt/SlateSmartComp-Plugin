#include "PluginEditor.h"

namespace
{
struct ParamMeta
{
    const char* id;
    const char* lockId;
    const char* title;
};

constexpr ParamMeta kKnobMeta[12] = {
    { "threshold",      "lock_threshold",  "Threshold" },
    { "ratio",          "lock_ratio",      "Ratio" },
    { "attack",         "lock_attack",     "Attack" },
    { "release",        "lock_release",    "Release" },
    { "knee",           "lock_knee",       "Knee" },
    { "spectral",       "lock_spectral",   "Spectral" },
    { "scHpf",          "lock_scHpf",      "SC HPF" },
    { "stereoLink",     "lock_stereoLink", "Link" },
    { "mix",            "lock_mix",        "Mix" },
    { "makeup",         "lock_makeup",     "Makeup" },
    { "ceiling",        "lock_ceiling",    "Ceiling" },
    { "smartIntensity", "",                "Smart Amt" }
};
}

SlateSmartCompAudioProcessorEditor::SlateSmartCompAudioProcessorEditor(SlateSmartCompAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p), visualizer(p)
{
    setLookAndFeel(&lookAndFeel);
    setSize(1040, 620);

    addAndMakeVisible(visualizer);

    modeBox.addItemList({ "Individual Track", "Master Bus" }, 1);
    profileBox.addItemList({ "Drum Bus", "Lead Vocal", "Kick & Sub", "Guitar & Keys", "Synth Bus",
                             "Streaming Master", "Club Master", "Transparent Master" }, 1);
    oversamplingBox.addItemList({ "1x Off", "2x HQ", "4x Mastering" }, 1);

    for (auto* c : { &modeBox, &profileBox, &oversamplingBox })
        addAndMakeVisible(c);

    bypassBtn.setClickingTogglesState(true);
    deltaBtn.setClickingTogglesState(true);
    addAndMakeVisible(bypassBtn);
    addAndMakeVisible(deltaBtn);

    modeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(processor.apvts, "mode", modeBox);
    profileAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(processor.apvts, "subPreset", profileBox);
    osAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(processor.apvts, "oversampling", oversamplingBox);
    bypassAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(processor.apvts, "bypass", bypassBtn);
    deltaAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(processor.apvts, "delta", deltaBtn);

    for (size_t i = 0; i < 12; ++i)
    {
        auto& slot = knobs[i];
        slot.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slot.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 18);
        addAndMakeVisible(slot.slider);

        slot.label.setText(kKnobMeta[i].title, juce::dontSendNotification);
        slot.label.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(slot.label);

        slot.sliderAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor.apvts, kKnobMeta[i].id, slot.slider);

        if (juce::String(kKnobMeta[i].lockId).isNotEmpty())
        {
            slot.lockBtn.setClickingTogglesState(true);
            addAndMakeVisible(slot.lockBtn);
            slot.lockAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
                processor.apvts, kKnobMeta[i].lockId, slot.lockBtn);

            slot.slider.onDragStart = [this, i]()
            {
                if (auto* pLock = processor.apvts.getParameter(kKnobMeta[i].lockId))
                    pLock->setValueNotifyingHost(1.0f);
            };
        }
    }

    startTimerHz(20);
}

SlateSmartCompAudioProcessorEditor::~SlateSmartCompAudioProcessorEditor()
{
    setLookAndFeel(nullptr);
}

void SlateSmartCompAudioProcessorEditor::timerCallback()
{
    for (size_t i = 0; i < 12; ++i)
    {
        if (juce::String(kKnobMeta[i].lockId).isNotEmpty())
        {
            const bool locked = *processor.apvts.getRawParameterValue(kKnobMeta[i].lockId) > 0.5f;
            knobs[i].slider.getProperties().set("isLocked", locked);
            knobs[i].lockBtn.setButtonText(locked ? "Locked" : "Auto");
            knobs[i].slider.repaint();
        }
    }
}

void SlateSmartCompAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(slatedsp::AbletonLookAndFeel::kBgCanvas));
    g.setColour(juce::Colour(slatedsp::AbletonLookAndFeel::kTextPrimary));
    g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    g.drawText("SlateSmartComp", 16, 12, 240, 24, juce::Justification::centredLeft);
}

void SlateSmartCompAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced(14);
    auto topBar = area.removeFromTop(34);
    topBar.removeFromLeft(180);
    modeBox.setBounds(topBar.removeFromLeft(150).reduced(2));
    profileBox.setBounds(topBar.removeFromLeft(170).reduced(2));
    oversamplingBox.setBounds(topBar.removeFromLeft(130).reduced(2));
    deltaBtn.setBounds(topBar.removeFromRight(96).reduced(2));
    bypassBtn.setBounds(topBar.removeFromRight(84).reduced(2));

    area.removeFromTop(10);
    visualizer.setBounds(area.removeFromTop(static_cast<int>(area.getHeight() * 0.48f)));
    area.removeFromTop(12);

    const int rowH = area.getHeight() / 2;
    const int colW = area.getWidth() / 6;

    for (int i = 0; i < 12; ++i)
    {
        const int r = i / 6;
        const int c = i % 6;
        auto cell = juce::Rectangle<int>(area.getX() + c * colW, area.getY() + r * rowH, colW, rowH).reduced(4);
        knobs[static_cast<size_t>(i)].label.setBounds(cell.removeFromTop(18));
        if (juce::String(kKnobMeta[i].lockId).isNotEmpty())
            knobs[static_cast<size_t>(i)].lockBtn.setBounds(cell.removeFromBottom(20).reduced(18, 0));
        knobs[static_cast<size_t>(i)].slider.setBounds(cell);
    }
}
