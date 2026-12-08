#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "SmartEngineerDSP.h"
#include "SpectralBalancer4Band.h"
#include "TruePeakLimiter.h"
#include <array>
#include <atomic>
#include <memory>

class SlateSmartCompAudioProcessor : public juce::AudioProcessor
{
public:
    SlateSmartCompAudioProcessor();
    ~SlateSmartCompAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Lock-free UI telemetry
    std::atomic<float> uiGainReductionDb { 0.0f };
    std::atomic<float> uiInputPeakDb { -60.0f };
    std::atomic<float> uiOutputPeakDb { -60.0f };
    std::atomic<float> uiShortTermLufs { -24.0f };
    std::atomic<float> uiCrestFactorDb { 8.0f };
    std::array<std::atomic<float>, 4> uiBandAttenDb {};
    slatedsp::SpectralBalancer4Band& getSpectralBalancer() { return spectralBalancer; }

private:
    slatedsp::SmartEngineerDSP smartEngineer;
    slatedsp::SpectralBalancer4Band spectralBalancer;
    slatedsp::TruePeakLimiter truePeakLimiter;

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampler;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> wetLookaheadDelay { 4096 };
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> dryLookaheadDelay { 4096 };
    slatedsp::StereoBiquad sidechainHpf;

    std::array<float, 4> lastBandRatios { 0.28f, 0.25f, 0.27f, 0.20f };
    float rmsDetector = 0.0f;
    float fastReleaseEnv = 0.0f;
    float slowReleaseEnv = 0.0f;
    int currentOversamplingIdx = 1;

    void updateParameterFromEngineer(const juce::String& paramId, float value);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SlateSmartCompAudioProcessor)
};
