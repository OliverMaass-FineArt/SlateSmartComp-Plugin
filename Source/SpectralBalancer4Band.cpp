#include "SpectralBalancer4Band.h"
#include <algorithm>
#include <cmath>

namespace slatedsp
{

namespace
{
constexpr float kPi = 3.14159265358979323846f;
}

void StereoBiquad::setPeak(double fs, float freq, float q, float gainDb)
{
    const float A = std::pow(10.0f, gainDb / 40.0f);
    const float w0 = 2.0f * kPi * std::clamp(freq, 20.0f, static_cast<float>(fs) * 0.45f) / static_cast<float>(fs);
    const float cosW = std::cos(w0);
    const float sinW = std::sin(w0);
    const float alpha = sinW / (2.0f * std::max(q, 0.1f));

    const float a0 = 1.0f + alpha / A;
    b0 = (1.0f + alpha * A) / a0;
    b1 = (-2.0f * cosW) / a0;
    b2 = (1.0f - alpha * A) / a0;
    a1 = (-2.0f * cosW) / a0;
    a2 = (1.0f - alpha / A) / a0;
}

void StereoBiquad::setLowShelf(double fs, float freq, float slope, float gainDb)
{
    const float A = std::pow(10.0f, gainDb / 40.0f);
    const float w0 = 2.0f * kPi * std::clamp(freq, 20.0f, static_cast<float>(fs) * 0.45f) / static_cast<float>(fs);
    const float cosW = std::cos(w0);
    const float sinW = std::sin(w0);
    const float alpha = sinW * 0.5f * std::sqrt(std::max(0.01f, (A + 1.0f / A) * (1.0f / slope - 1.0f) + 2.0f));
    const float twoSqrtAAlpha = 2.0f * std::sqrt(A) * alpha;

    const float a0 = (A + 1.0f) + (A - 1.0f) * cosW + twoSqrtAAlpha;
    b0 = (A * ((A + 1.0f) - (A - 1.0f) * cosW + twoSqrtAAlpha)) / a0;
    b1 = (2.0f * A * ((A - 1.0f) - (A + 1.0f) * cosW)) / a0;
    b2 = (A * ((A + 1.0f) - (A - 1.0f) * cosW - twoSqrtAAlpha)) / a0;
    a1 = (-2.0f * ((A - 1.0f) + (A + 1.0f) * cosW)) / a0;
    a2 = ((A + 1.0f) + (A - 1.0f) * cosW - twoSqrtAAlpha) / a0;
}

void StereoBiquad::setHighShelf(double fs, float freq, float slope, float gainDb)
{
    const float A = std::pow(10.0f, gainDb / 40.0f);
    const float w0 = 2.0f * kPi * std::clamp(freq, 20.0f, static_cast<float>(fs) * 0.45f) / static_cast<float>(fs);
    const float cosW = std::cos(w0);
    const float sinW = std::sin(w0);
    const float alpha = sinW * 0.5f * std::sqrt(std::max(0.01f, (A + 1.0f / A) * (1.0f / slope - 1.0f) + 2.0f));
    const float twoSqrtAAlpha = 2.0f * std::sqrt(A) * alpha;

    const float a0 = (A + 1.0f) - (A - 1.0f) * cosW + twoSqrtAAlpha;
    b0 = (A * ((A + 1.0f) + (A - 1.0f) * cosW + twoSqrtAAlpha)) / a0;
    b1 = (-2.0f * A * ((A - 1.0f) + (A + 1.0f) * cosW)) / a0;
    b2 = (A * ((A + 1.0f) + (A - 1.0f) * cosW - twoSqrtAAlpha)) / a0;
    a1 = (2.0f * ((A - 1.0f) - (A + 1.0f) * cosW)) / a0;
    a2 = ((A + 1.0f) - (A - 1.0f) * cosW - twoSqrtAAlpha) / a0;
}

void StereoBiquad::setHighPass(double fs, float freq, float q)
{
    const float w0 = 2.0f * kPi * std::clamp(freq, 20.0f, static_cast<float>(fs) * 0.45f) / static_cast<float>(fs);
    const float cosW = std::cos(w0);
    const float sinW = std::sin(w0);
    const float alpha = sinW / (2.0f * std::max(q, 0.1f));

    const float a0 = 1.0f + alpha;
    b0 = ((1.0f + cosW) * 0.5f) / a0;
    b1 = (-(1.0f + cosW)) / a0;
    b2 = ((1.0f + cosW) * 0.5f) / a0;
    a1 = (-2.0f * cosW) / a0;
    a2 = (1.0f - alpha) / a0;
}

void SpectralBalancer4Band::prepare(const juce::dsp::ProcessSpec& spec)
{
    sampleRate = std::max(spec.sampleRate, 8000.0);

    // Sidechain analysis bandpass/lowpass detectors (zero audio coloring)
    detSubLp.setLowShelf(sampleRate, 110.0f, 0.7f, 0.0f);
    detSubLp.setPeak(sampleRate, 65.0f, 0.7f, 6.0f);
    detMudBp.setPeak(sampleRate, 280.0f, 1.1f, 6.0f);
    detHarshBp.setPeak(sampleRate, 3300.0f, 1.3f, 6.0f);
    detAirHp.setHighPass(sampleRate, 6500.0f, 0.707f);

    reset();
}

void SpectralBalancer4Band::reset()
{
    eqSubShelf.reset();
    eqMudBell.reset();
    eqHarshBell.reset();
    eqAirShelf.reset();
    detSubLp.reset();
    detMudBp.reset();
    detHarshBp.reset();
    detAirHp.reset();

    bandEnvelopes.fill(0.0f);
    bandGainDb.fill(0.0f);
    bandEnergyRatios = { 0.28f, 0.25f, 0.27f, 0.20f };
    fifoIn.fill(0.0f);
    fifoOut.fill(0.0f);
    fifoIndexIn = 0;
    fifoIndexOut = 0;
    inReady = false;
    outReady = false;
}

void SpectralBalancer4Band::process(juce::AudioBuffer<float>& buffer,
                                    float spectralAmount,
                                    bool isMasterBus,
                                    std::array<float, 4>& outBandAttenDb,
                                    std::array<float, 4>& outBandRatios)
{
    const int nCh = buffer.getNumChannels();
    const int nSmp = buffer.getNumSamples();
    if (nCh == 0 || nSmp == 0)
        return;

    // 1. Sidechain spectral energy estimation (does not split or smear the audio path)
    double sq[4] { 0.0, 0.0, 0.0, 0.0 };
    for (int i = 0; i < nSmp; ++i)
    {
        const float l = buffer.getSample(0, i);
        const float r = (nCh > 1) ? buffer.getSample(1, i) : l;
        const float mono = 0.5f * (l + r);

        const float s0 = detSubLp.processSample(0, mono) - mono;
        const float s1 = detMudBp.processSample(0, mono) - mono;
        const float s2 = detHarshBp.processSample(0, mono) - mono;
        const float s3 = detAirHp.processSample(0, mono);

        sq[0] += static_cast<double>(s0) * static_cast<double>(s0);
        sq[1] += static_cast<double>(s1) * static_cast<double>(s1);
        sq[2] += static_cast<double>(s2) * static_cast<double>(s2);
        sq[3] += static_cast<double>(s3) * static_cast<double>(s3);
    }

    const float envAlpha = 1.0f - std::exp(-static_cast<float>(nSmp) / static_cast<float>(sampleRate * 0.095));
    float totalEnergy = 1e-8f;
    for (size_t b = 0; b < 4; ++b)
    {
        const float rms = std::sqrt(static_cast<float>(sq[b] / static_cast<double>(nSmp)));
        bandEnvelopes[b] += envAlpha * (rms - bandEnvelopes[b]);
        totalEnergy += bandEnvelopes[b];
    }

    // Ideal musical pink/mix energy balance across Sub, Mud, Harsh, Air
    const std::array<float, 4> idealWeights = isMasterBus
        ? std::array<float, 4> { 0.32f, 0.24f, 0.25f, 0.19f }
        : std::array<float, 4> { 0.30f, 0.22f, 0.28f, 0.20f };

    for (size_t b = 0; b < 4; ++b)
    {
        bandEnergyRatios[b] = bandEnvelopes[b] / totalEnergy;
        outBandRatios[b] = bandEnergyRatios[b];
    }

    // Rule: Protect kick & sub weight! Only tame sub if >44% overwhelming boom; allow gentle +0.8dB warmth if thin
    const float subDiff = bandEnergyRatios[0] - idealWeights[0];
    const float targetSubDb = (subDiff > 0.14f)
        ? -std::min(2.0f, (subDiff - 0.14f) * 14.0f * spectralAmount)
        : std::clamp(-subDiff * 4.5f * spectralAmount, -0.5f, 0.8f);

    // Rule: Clean boxy 280 Hz mud & piercing 3.3 kHz harshness cleanly in series
    const float mudExcess = std::max(0.0f, bandEnergyRatios[1] - idealWeights[1]);
    const float targetMudDb = -std::min(isMasterBus ? 2.5f : 3.5f, mudExcess * 20.0f * spectralAmount);

    const float harshExcess = std::max(0.0f, bandEnergyRatios[2] - idealWeights[2]);
    const float targetHarshDb = -std::min(isMasterBus ? 2.2f : 3.2f, harshExcess * 18.0f * spectralAmount);

    const float airDiff = idealWeights[3] - bandEnergyRatios[3];
    const float targetAirDb = std::clamp(airDiff * 8.0f * spectralAmount, -1.5f, 1.8f);

    const std::array<float, 4> targets { targetSubDb, targetMudDb, targetHarshDb, targetAirDb };
    for (size_t b = 0; b < 4; ++b)
    {
        bandGainDb[b] += 0.12f * (targets[b] - bandGainDb[b]);
        outBandAttenDb[b] = bandGainDb[b];
    }

    eqSubShelf.setLowShelf(sampleRate, 70.0f, 0.707f, bandGainDb[0]);
    eqMudBell.setPeak(sampleRate, 280.0f, 1.05f, bandGainDb[1]);
    eqHarshBell.setPeak(sampleRate, 3300.0f, 1.35f, bandGainDb[2]);
    eqAirShelf.setHighShelf(sampleRate, 10500.0f, 0.707f, bandGainDb[3]);

    // 2. Apply phase-clean series parametric EQ (bit-transparent when gain = 0 dB)
    const int procCh = std::min(nCh, 2);
    for (int ch = 0; ch < procCh; ++ch)
    {
        float* ptr = buffer.getWritePointer(ch);
        for (int i = 0; i < nSmp; ++i)
        {
            float s = ptr[i];
            s = eqSubShelf.processSample(ch, s);
            s = eqMudBell.processSample(ch, s);
            s = eqHarshBell.processSample(ch, s);
            s = eqAirShelf.processSample(ch, s);
            ptr[i] = s;
        }
    }
}

void SpectralBalancer4Band::pushFftInputSamples(const juce::AudioBuffer<float>& buffer, bool isOutput)
{
    const int nCh = buffer.getNumChannels();
    const int nSmp = buffer.getNumSamples();
    if (nCh == 0) return;

    auto& fifo = isOutput ? fifoOut : fifoIn;
    auto& idx = isOutput ? fifoIndexOut : fifoIndexIn;
    auto& ready = isOutput ? outReady : inReady;

    for (int i = 0; i < nSmp; ++i)
    {
        float mono = 0.0f;
        for (int ch = 0; ch < nCh; ++ch)
            mono += buffer.getSample(ch, i);
        mono /= static_cast<float>(nCh);

        fifo[static_cast<size_t>(idx++)] = mono;
        if (idx >= kFftSize)
        {
            idx = 0;
            ready = true;
        }
    }
}

void SpectralBalancer4Band::computeDisplaySpectrum(std::array<float, kNumDisplayBins>& inBinsDb,
                                                   std::array<float, kNumDisplayBins>& outBinsDb)
{
    auto renderFft = [this](const std::array<float, kFftSize>& src, std::array<float, kNumDisplayBins>& dst)
    {
        std::fill(fftWork.begin(), fftWork.end(), 0.0f);
        std::copy(src.begin(), src.end(), fftWork.begin());
        hannWindow.multiplyWithWindowingTable(fftWork.data(), static_cast<size_t>(kFftSize));
        forwardFft.performFrequencyOnlyForwardTransform(fftWork.data());

        for (int b = 0; b < kNumDisplayBins; ++b)
        {
            const float norm = static_cast<float>(b) / static_cast<float>(kNumDisplayBins - 1);
            const float freq = 20.0f * std::pow(1000.0f, norm);
            const int fftBin = std::clamp(static_cast<int>(freq * static_cast<float>(kFftSize) / static_cast<float>(sampleRate)),
                                          1, (kFftSize / 2) - 1);
            const float mag = fftWork[static_cast<size_t>(fftBin)] / static_cast<float>(kFftSize / 2);
            dst[static_cast<size_t>(b)] = std::clamp(juce::Decibels::gainToDecibels(mag, -72.0f), -72.0f, 0.0f);
        }
    };

    if (inReady)
    {
        renderFft(fifoIn, inBinsDb);
        inReady = false;
    }
    if (outReady)
    {
        renderFft(fifoOut, outBinsDb);
        outReady = false;
    }
}

} // namespace slatedsp
