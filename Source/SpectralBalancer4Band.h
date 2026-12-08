#pragma once

#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cmath>

namespace slatedsp
{

struct StereoBiquad
{
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float z1[2] { 0.0f, 0.0f };
    float z2[2] { 0.0f, 0.0f };

    void reset()
    {
        z1[0] = z1[1] = 0.0f;
        z2[0] = z2[1] = 0.0f;
    }

    inline float processSample(int ch, float x) noexcept
    {
        const float y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch];
        z2[ch] = b2 * x - a2 * y;
        return y;
    }

    void setPeak(double fs, float freq, float q, float gainDb);
    void setLowShelf(double fs, float freq, float slope, float gainDb);
    void setHighShelf(double fs, float freq, float slope, float gainDb);
    void setHighPass(double fs, float freq, float q);
};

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
                 std::array<float, 4>& outBandAttenDb,
                 std::array<float, 4>& outBandRatios);

    void pushFftInputSamples(const juce::AudioBuffer<float>& buffer, bool isOutput);
    void computeDisplaySpectrum(std::array<float, kNumDisplayBins>& inBinsDb,
                                std::array<float, kNumDisplayBins>& outBinsDb);

private:
    double sampleRate = 48000.0;

    // 4 dynamic series parametric filters (zero crossover smear!)
    StereoBiquad eqSubShelf;   // 70 Hz low shelf
    StereoBiquad eqMudBell;    // 280 Hz boxy mud cut
    StereoBiquad eqHarshBell;  // 3.3 kHz harshness tamer
    StereoBiquad eqAirShelf;   // 10.5 kHz air polish

    // Sidechain analysis bandpass/shelf detectors
    StereoBiquad detSubLp, detMudBp, detHarshBp, detAirHp;

    std::array<float, 4> bandEnvelopes { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, 4> bandGainDb { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, 4> bandEnergyRatios { 0.28f, 0.25f, 0.27f, 0.20f };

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
