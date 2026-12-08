#pragma once

#include <juce_dsp/juce_dsp.h>
#include <array>

namespace slatedsp
{

class SpectralBalancer4Band
{
public:
    static constexpr int kFftOrder = 11;
    static constexpr int kFftSize = 1 << kFftOrder;
    static constexpr int kNumDisplayBins = 64;

    void prepare(const juce::dsp::ProcessSpec& spec);
    void reset();

    void process(juce::AudioBuffer<float>& buffer,
                 float spectralAmount,
                 bool isMasterBus,
                 std::array<float, 4>& outBandAttenDb);

    void pushFftInputSamples(const juce::AudioBuffer<float>& buffer, bool isOutput);
    void computeDisplaySpectrum(std::array<float, kNumDisplayBins>& inBinsDb,
                                std::array<float, kNumDisplayBins>& outBinsDb);

private:
    double sampleRate = 48000.0;

    juce::dsp::LinkwitzRileyFilter<float> lp120, hp120;
    juce::dsp::LinkwitzRileyFilter<float> lp500, hp500;
    juce::dsp::LinkwitzRileyFilter<float> lp5000, hp5000;

    juce::AudioBuffer<float> bandLow, bandLowMid, bandHighMid, bandAir;
    std::array<float, 4> bandEnvelopes { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, 4> bandGainDb { 0.0f, 0.0f, 0.0f, 0.0f };

    juce::dsp::FFT forwardFft { kFftOrder };
    juce::dsp::WindowingFunction<float> hannWindow { static_cast<size_t>(kFftSize),
                                                     juce::dsp::WindowingFunction<float>::hann };

    std::array<float, kFftSize> fifoIn {};
    std::array<float, kFftSize> fifoOut {};
    std::array<float, kFftSize * 2> fftWork {};
    int fifoIndexIn = 0;
    int fifoIndexOut = 0;
    bool inReady = false;
    bool outReady = false;
};

} // namespace slatedsp
