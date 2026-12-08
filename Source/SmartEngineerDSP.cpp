#include "SmartEngineerDSP.h"
#include <algorithm>
#include <cmath>

namespace slatedsp
{

namespace
{
inline float linToDb(float v) { return 20.0f * std::log10(std::max(v, 1e-6f)); }
inline float clampf(float x, float lo, float hi) { return std::max(lo, std::min(hi, x)); }
}

void SmartEngineerDSP::prepare(double sampleRate, int /*maxBlockSize*/)
{
    fs = std::max(sampleRate, 8000.0);
    reset();
}

void SmartEngineerDSP::reset()
{
    prevEnvelope = 0.0f;
    shortTermPower = 1e-6f;
    transientFast = 0.0f;
    transientSlow = 1e-5f;
    smoothedState = CompressorParameters{};
}

AnalysisSnapshot SmartEngineerDSP::analyzeBlock(const juce::AudioBuffer<float>& buffer)
{
    AnalysisSnapshot out;
    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numChannels == 0 || numSamples == 0)
        return out;

    double sumSq = 0.0;
    float peak = 0.0f;
    double fluxSum = 0.0;

    float prevMono = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        float mono = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float s = buffer.getSample(ch, i);
            peak = std::max(peak, std::abs(s));
            mono += s;
        }
        mono /= static_cast<float>(numChannels);
        sumSq += static_cast<double>(mono) * static_cast<double>(mono);

        const float diff = std::abs(mono - prevMono);
        fluxSum += static_cast<double>(diff);
        prevMono = mono;
    }

    const float blockRms = std::sqrt(static_cast<float>(sumSq / static_cast<double>(numSamples)));
    const float rmsDb = linToDb(blockRms);
    const float peakDb = linToDb(peak);

    const float blockSec = static_cast<float>(numSamples) / static_cast<float>(fs);
    const float lufsAlpha = 1.0f - std::exp(-blockSec / 0.400f);
    shortTermPower += lufsAlpha * ((blockRms * blockRms) - shortTermPower);

    const float meanFlux = static_cast<float>(fluxSum / static_cast<double>(numSamples));
    const float tFastAlpha = 1.0f - std::exp(-blockSec / 0.020f);
    const float tSlowAlpha = 1.0f - std::exp(-blockSec / 0.500f);
    transientFast += tFastAlpha * (meanFlux - transientFast);
    transientSlow += tSlowAlpha * (meanFlux - transientSlow);

    out.rmsDb = rmsDb;
    out.truePeakDb = peakDb;
    out.crestFactorDb = clampf(peakDb - rmsDb, 1.0f, 24.0f);
    out.transientDensity = clampf((transientFast / std::max(transientSlow, 1e-5f) - 0.8f) * 0.5f, 0.0f, 1.0f);
    out.shortTermLufs = linToDb(std::sqrt(shortTermPower)) - 0.691f;
    return out;
}

CompressorParameters SmartEngineerDSP::computeOptimalParameters(
    const AnalysisSnapshot& analysis,
    const EngineerConfig& config,
    const CompressorParameters& manualValues,
    const ParameterLocks& locks,
    double blockDurationSec)
{
    CompressorParameters target;
    const bool isMaster = (config.mode == ProcessingMode::MasterBus);
    const float intensity = clampf(config.smartIntensity, 0.0f, 1.0f);

    // 1. Optimal Threshold tracks RMS + Crest Factor for controlled 1.5 - 6 dB GR
    const float desiredGr = isMaster ? (1.8f + intensity * 2.2f) : (3.0f + intensity * 4.5f);
    target.thresholdDb = clampf(analysis.rmsDb - (analysis.crestFactorDb * 0.25f) + 4.5f - desiredGr, -42.0f, -2.0f);

    // 2. Ratio adapts to crest factor & mode (gentle glue on Master Bus, firmer control on tracks)
    if (isMaster)
    {
        target.ratio = clampf(1.5f + (analysis.crestFactorDb - 6.0f) * 0.14f * intensity, 1.3f, 3.2f);
        target.kneeDb = clampf(6.0f + intensity * 6.0f, 2.0f, 14.0f);
    }
    else
    {
        target.ratio = clampf(2.2f + (analysis.crestFactorDb - 5.0f) * 0.35f * intensity, 1.8f, 8.0f);
        target.kneeDb = clampf(3.0f + (1.0f - analysis.transientDensity) * 6.0f, 1.0f, 12.0f);
    }

    // 3. Program-dependent Attack & Release (preserve punch when transientDensity is high)
    if (isMaster)
    {
        target.attackMs = clampf(18.0f + analysis.transientDensity * 22.0f, 8.0f, 55.0f);
        target.releaseMs = clampf(140.0f - analysis.transientDensity * 60.0f, 60.0f, 320.0f);
        target.scHpfHz = clampf(55.0f + analysis.subEnergyRatio * 35.0f, 30.0f, 110.0f);
        target.stereoLinkPct = clampf(78.0f + intensity * 14.0f, 50.0f, 100.0f);
    }
    else
    {
        target.attackMs = clampf(6.0f + analysis.transientDensity * 28.0f, 1.5f, 45.0f);
        target.releaseMs = clampf(95.0f + (1.0f - analysis.transientDensity) * 140.0f, 35.0f, 400.0f);
        target.scHpfHz = (config.subPresetIndex == 2) ? 45.0f : 95.0f;
        target.stereoLinkPct = 95.0f;
    }

    // 4. Spectral Balance amount responds to mud/harshness deviation
    const float spectralTiltImbalance = std::abs(analysis.lowMidMudRatio - 0.25f) + std::abs(analysis.harshPresenceRatio - 0.25f);
    target.spectralAmount = clampf((isMaster ? 0.42f : 0.62f) * intensity + spectralTiltImbalance * 0.45f, 0.0f, 1.0f);

    target.mixPct = isMaster ? 100.0f : clampf(100.0f - analysis.transientDensity * 18.0f * intensity, 65.0f, 100.0f);
    target.ceilingDb = isMaster ? -1.00f : -0.3f;

    // 5. Compensate unlocked parameters if user locked Threshold or Ratio manually
    const float activeThresh = locks.threshold ? manualValues.thresholdDb : target.thresholdDb;
    const float activeRatio = locks.ratio ? manualValues.ratio : target.ratio;
    const float estOver = std::max(0.0f, analysis.rmsDb + 3.0f - activeThresh);
    const float estGr = estOver * (1.0f - 1.0f / std::max(activeRatio, 1.01f));

    // Auto-makeup gain aims toward target LUFS while protecting headroom
    const float lufsDelta = clampf(config.targetLufs - analysis.shortTermLufs, -4.0f, 8.0f);
    target.makeupDb = clampf(estGr * 0.72f + lufsDelta * 0.35f, -6.0f, 14.0f);

    // Smooth unlocked parameters using engineerSpeed
    const float tauSec = clampf(1.8f - (config.engineerSpeed / 100.0f) * 1.45f, 0.18f, 2.0f);
    const float alpha = 1.0f - std::exp(-static_cast<float>(blockDurationSec) / tauSec);

    auto smoothOrLock = [alpha](float& state, float tgt, float manualVal, bool locked) -> float
    {
        if (locked)
        {
            state = manualVal;
            return manualVal;
        }
        state += alpha * (tgt - state);
        return state;
    };

    CompressorParameters out;
    out.thresholdDb    = smoothOrLock(smoothedState.thresholdDb, target.thresholdDb, manualValues.thresholdDb, locks.threshold);
    out.ratio          = smoothOrLock(smoothedState.ratio, target.ratio, manualValues.ratio, locks.ratio);
    out.attackMs       = smoothOrLock(smoothedState.attackMs, target.attackMs, manualValues.attackMs, locks.attack);
    out.releaseMs      = smoothOrLock(smoothedState.releaseMs, target.releaseMs, manualValues.releaseMs, locks.release);
    out.kneeDb         = smoothOrLock(smoothedState.kneeDb, target.kneeDb, manualValues.kneeDb, locks.knee);
    out.spectralAmount = smoothOrLock(smoothedState.spectralAmount, target.spectralAmount, manualValues.spectralAmount, locks.spectralAmount);
    out.scHpfHz        = smoothOrLock(smoothedState.scHpfHz, target.scHpfHz, manualValues.scHpfHz, locks.scHpf);
    out.stereoLinkPct  = smoothOrLock(smoothedState.stereoLinkPct, target.stereoLinkPct, manualValues.stereoLinkPct, locks.stereoLink);
    out.mixPct         = smoothOrLock(smoothedState.mixPct, target.mixPct, manualValues.mixPct, locks.mix);
    out.makeupDb       = smoothOrLock(smoothedState.makeupDb, target.makeupDb, manualValues.makeupDb, locks.makeup);
    out.ceilingDb      = locks.ceiling ? manualValues.ceilingDb : target.ceilingDb;
    return out;
}

} // namespace slatedsp
