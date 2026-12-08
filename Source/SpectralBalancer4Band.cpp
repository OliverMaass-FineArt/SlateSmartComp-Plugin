#include "SpectralBalancer4Band.h"
#include <algorithm>
#include <cmath>

namespace slatedsp
{

void SpectralBalancer4Band::prepare(const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    const auto nCh = static_cast<int>(spec.numChannels);
    const auto nSmp = static_cast<int>(spec.maximumBlockSize);

    bandLow.setSize(nCh, nSmp);
    bandLowMid.setSize(nCh, nSmp);
    bandHighMid.setSize(nCh, nSmp);
    bandAir.setSize(nCh, nSmp);

    for (auto* f : { &lp120, &hp120, &lp500, &hp500, &lp5000, &hp5000 })
        f->prepare(spec);

    lp120.setType(juce::dsp::LinkwitzRileyFilterType::lowpass);
    hp120.setType(juce::dsp::LinkwitzRileyFilterType::highpass);
    lp120.setCutoffFrequency(120.0f);
    hp120.setCutoffFrequency(120.0f);

    lp500.setType(juce::dsp::LinkwitzRileyFilterType::lowpass);
    hp500.setType(juce::dsp::LinkwitzRileyFilterType::highpass);
    lp500.setCutoffFrequency(500.0f);
    hp500.setCutoffFrequency(500.0f);

    lp5000.setType(juce::dsp::LinkwitzRileyFilterType::lowpass);
    hp5000.setType(juce::dsp::LinkwitzRileyFilterType::highpass);
    lp5000.setCutoffFrequency(5000.0f);
    hp5000.setCutoffFrequency(5000.0f);

    reset();
}

void SpectralBalancer4Band::reset()
{
    for (auto* f : { &lp120, &hp120, &lp500, &hp500, &lp5000, &hp5000 })
        f->reset();

    bandEnvelopes.fill(0.0f);
    bandGainDb.fill(0.0f);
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
                                    std::array<float, 4>& outBandAttenDb)
{
    const int nCh = buffer.getNumChannels();
    const int nSmp = buffer.getNumSamples();
    if (nCh == 0 || nSmp == 0)
        return;

    bandLow.makeCopyOf(buffer, true);
    bandLowMid.makeCopyOf(buffer, true);
    bandHighMid.makeCopyOf(buffer, true);
    bandAir.makeCopyOf(buffer, true);

    juce::dsp::AudioBlock<float> blkLow(bandLow.getArrayOfWritePointers(), static_cast<size_t>(nCh), static_cast<size_t>(nSmp));
    juce::dsp::AudioBlock<float> blkLowMid(bandLowMid.getArrayOfWritePointers(), static_cast<size_t>(nCh), static_cast<size_t>(nSmp));
    juce::dsp::AudioBlock<float> blkHighMid(bandHighMid.getArrayOfWritePointers(), static_cast<size_t>(nCh), static_cast<size_t>(nSmp));
    juce::dsp::AudioBlock<float> blkAir(bandAir.getArrayOfWritePointers(), static_cast<size_t>(nCh), static_cast<size_t>(nSmp));

    lp120.process(juce::dsp::ProcessContextReplacing<float>(blkLow));
    hp120.process(juce::dsp::ProcessContextReplacing<float>(blkLowMid));
    lp500.process(juce::dsp::ProcessContextReplacing<float>(blkLowMid));

    hp500.process(juce::dsp::ProcessContextReplacing<float>(blkHighMid));
    lp5000.process(juce::dsp::ProcessContextReplacing<float>(blkHighMid));
    hp5000.process(juce::dsp::ProcessContextReplacing<float>(blkAir));

    const std::array<juce::AudioBuffer<float>*, 4> bands { &bandLow, &bandLowMid, &bandHighMid, &bandAir };
    // Target per-band energy weights (Sub, Low-Mid Mud, Presence, Air)
    const std::array<float, 4> idealWeights = isMasterBus
        ? std::array<float, 4> { 0.30f, 0.25f, 0.27f, 0.18f }
        : std::array<float, 4> { 0.26f, 0.23f, 0.31f, 0.20f };

    float totalEnergy = 1e-8f;
    std::array<float, 4> bandRms {};
    const float envAlpha = 1.0f - std::exp(-static_cast<float>(nSmp) / static_cast<float>(sampleRate * 0.085));

    for (size_t b = 0; b < 4; ++b)
    {
        double sq = 0.0;
        for (int ch = 0; ch < nCh; ++ch)
        {
            const float* ptr = bands[b]->getReadPointer(ch);
            for (int i = 0; i < nSmp; ++i)
                sq += static_cast<double>(ptr[i]) * static_cast<double>(ptr[i]);
        }
        const float rms = std::sqrt(static_cast<float>(sq / static_cast<double>(nCh * nSmp)));
        bandEnvelopes[b] += envAlpha * (rms - bandEnvelopes[b]);
        bandRms[b] = bandEnvelopes[b];
        totalEnergy += bandRms[b];
    }

    const float maxAtten = isMasterBus ? 4.5f : 7.5f;
    for (size_t b = 0; b < 4; ++b)
    {
        const float ratio = bandRms[b] / totalEnergy;
        const float excess = std::max(0.0f, ratio - idealWeights[b]);
        const float targetDb = -std::min(maxAtten, excess * 28.0f * spectralAmount);
        bandGainDb[b] += 0.15f * (targetDb - bandGainDb[b]);
        outBandAttenDb[b] = bandGainDb[b];
        bands[b]->applyGain(juce::Decibels::decibelsToGain(bandGainDb[b]));
    }

    buffer.clear();
    for (size_t b = 0; b < 4; ++b)
    {
        for (int ch = 0; ch < nCh; ++ch)
            buffer.addFrom(ch, 0, *bands[b], ch, 0, nSmp);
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
