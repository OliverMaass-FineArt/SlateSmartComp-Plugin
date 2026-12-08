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
    shortTermPower = 1e-6f;
    transientFast = 0.0f;
    transientSlow = 1e-5f;
    smoothedState = CompressorParameters{};
}

AnalysisSnapshot SmartEngineerDSP::analyzeBlock(const juce::AudioBuffer<float>& buffer,
                                                const std::array<float, 4>& spectralRatios)
{
    AnalysisSnapshot out;
    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numChannels == 0 || numSamples == 0)
        return out;

    double sumSqMid = 0.0;
    double sumSqSide = 0.0;
    float peak = 0.0f;
    double fluxSum = 0.0;

    float prevMono = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        const float l = buffer.getSample(0, i);
        const float r = (numChannels > 1) ? buffer.getSample(1, i) : l;
        peak = std::max(peak, std::max(std::abs(l), std::abs(r)));

        const float mid = 0.5f * (l + r);
        const float side = 0.5f * (l - r);
        sumSqMid += static_cast<double>(mid) * static_cast<double>(mid);
        sumSqSide += static_cast<double>(side) * static_cast<double>(side);

        const float diff = std::abs(mid - prevMono);
        fluxSum += static_cast<double>(diff);
        prevMono = mid;
    }

    const float blockRms = std::sqrt(static_cast<float>((sumSqMid + sumSqSide) / static_cast<double>(numSamples)));
    const float rmsDb = linToDb(blockRms);
    const float peakDb = linToDb(peak);

    const float blockSec = static_cast<float>(numSamples) / static_cast<float>(fs);
    const float lufsAlpha = 1.0f - std::exp(-blockSec / 0.400f);
    shortTermPower += lufsAlpha * ((blockRms * blockRms) - shortTermPower);

    const float meanFlux = static_cast<float>(fluxSum / static_cast<double>(numSamples));
    const float tFastAlpha = 1.0f - std::exp(-blockSec / 0.015f);
    const float tSlowAlpha = 1.0f - std::exp(-blockSec / 0.450f);
    transientFast += tFastAlpha * (meanFlux - transientFast);
    transientSlow += tSlowAlpha * (meanFlux - transientSlow);

    out.rmsDb = rmsDb;
    out.truePeakDb = peakDb;
    out.crestFactorDb = clampf(peakDb - rmsDb, 1.0f, 24.0f);
    out.transientDensity = clampf((transientFast / std::max(transientSlow, 1e-5f) - 0.75f) * 0.55f, 0.0f, 1.0f);
    out.shortTermLufs = linToDb(std::sqrt(shortTermPower)) - 0.691f;

    out.subEnergyRatio = spectralRatios[0];
    out.lowMidMudRatio = spectralRatios[1];
    out.harshPresenceRatio = spectralRatios[2];
    out.airRatio = spectralRatios[3];
    out.stereoWidthRatio = clampf(static_cast<float>(sumSqSide / std::max(sumSqMid + sumSqSide, 1e-9)), 0.0f, 1.0f);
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

    // Silence/noise-floor guardrail: hold gentle neutral settings below -54 dBFS
    if (analysis.rmsDb < -54.0f)
    {
        target.thresholdDb = -20.0f;
        target.ratio = isMaster ? 1.8f : 2.5f;
        target.attackMs = isMaster ? 24.0f : 22.0f;
        target.releaseMs = isMaster ? 140.0f : 90.0f;
        target.kneeDb = 6.0f;
        target.spectralAmount = 0.35f * intensity;
        target.scHpfHz = isMaster ? 70.0f : 95.0f;
        target.stereoLinkPct = 85.0f;
        target.mixPct = isMaster ? 100.0f : 85.0f;
        target.makeupDb = 0.0f;
        target.ceilingDb = isMaster ? -1.00f : -0.3f;
    }
    else
    {
        // Rule 1: Sub-bass & Punch Protection ("Thrust" Sidechain HPF)
        // High sub-weight signals (drum loops, kick/bass) raise SC HPF so sub energy doesn't pump or choke
        if (isMaster)
        {
            target.scHpfHz = clampf(55.0f + analysis.subEnergyRatio * 110.0f, 45.0f, 120.0f);
        }
        else
        {
            const float kickBias = (config.subPresetIndex == 0 || config.subPresetIndex == 2) ? 20.0f : 0.0f;
            target.scHpfHz = clampf(75.0f + analysis.subEnergyRatio * 130.0f + kickBias, 60.0f, 165.0f);
        }

        // Rule 2: Transient-Preserving Attack & Groove-Locked Auto-Release
        // Percussive material (high crest + high transientDensity) opens Attack (20-38ms) so punch hits untouched
        const float punchFactor = clampf((analysis.crestFactorDb - 6.0f) / 10.0f * 0.6f + analysis.transientDensity * 0.4f, 0.0f, 1.0f);
        if (isMaster)
        {
            target.attackMs = clampf(16.0f + punchFactor * 24.0f, 10.0f, 45.0f);
            target.releaseMs = clampf(165.0f - analysis.transientDensity * 75.0f, 70.0f, 280.0f);
        }
        else
        {
            target.attackMs = clampf(14.0f + punchFactor * 26.0f, 8.0f, 45.0f);
            target.releaseMs = clampf(110.0f - analysis.transientDensity * 55.0f, 45.0f, 240.0f);
        }

        // Rule 3: Musical Target Gain Reduction (1.5-3.5 dB Master Glue, 2.5-5.5 dB Track Punch)
        const float desiredGr = isMaster ? (1.4f + intensity * 2.1f) : (2.2f + intensity * 3.4f);
        target.thresholdDb = clampf(analysis.rmsDb + 2.5f - desiredGr * 1.45f, -38.0f, -4.0f);

        if (isMaster)
        {
            target.ratio = clampf(1.4f + (analysis.crestFactorDb - 5.5f) * 0.12f * intensity, 1.3f, 2.8f);
            target.kneeDb = clampf(7.0f + intensity * 6.0f, 4.0f, 14.0f);
        }
        else
        {
            target.ratio = clampf(2.0f + (analysis.crestFactorDb - 5.0f) * 0.25f * intensity, 1.8f, 5.5f);
            target.kneeDb = clampf(4.5f + (1.0f - analysis.transientDensity) * 5.0f, 3.0f, 12.0f);
        }

        // Rule 4: Stereo Link adapts to stereo width (tighter mono focus on kick/bass, open sides on wide masters)
        target.stereoLinkPct = isMaster
            ? clampf(82.0f - analysis.stereoWidthRatio * 24.0f, 55.0f, 95.0f)
            : clampf(92.0f - analysis.stereoWidthRatio * 15.0f, 70.0f, 100.0f);

        // Rule 5: Spectral Balance responds to mud (160-450Hz) & harshness (2.2-5kHz)
        const float spectralExcess = std::max(0.0f, analysis.lowMidMudRatio - 0.26f)
                                   + std::max(0.0f, analysis.harshPresenceRatio - 0.27f);
        target.spectralAmount = clampf((isMaster ? 0.38f : 0.55f) * intensity + spectralExcess * 1.4f, 0.0f, 0.95f);

        // Rule 6: Extreme-Settings NY Parallel Safety & Equal-Loudness Auto-Makeup
        const float activeThresh = locks.threshold ? manualValues.thresholdDb : target.thresholdDb;
        const float activeRatio = locks.ratio ? manualValues.ratio : target.ratio;
        const float estOver = std::max(0.0f, analysis.rmsDb + 2.0f - activeThresh);
        const float estGr = estOver * (1.0f - 1.0f / std::max(activeRatio, 1.01f));

        // If manual settings or signal push GR > 6 dB, pull Mix back into punchy NY Parallel zone
        // and soften the knee so even extreme settings sound thick and musical
        if (!locks.knee && estGr > 6.0f)
            target.kneeDb = clampf(target.kneeDb + (estGr - 6.0f) * 0.8f, 4.0f, 16.0f);

        if (isMaster)
        {
            target.mixPct = (estGr > 5.0f) ? clampf(100.0f - (estGr - 5.0f) * 4.5f, 65.0f, 100.0f) : 100.0f;
        }
        else
        {
            const float baseMix = 92.0f - analysis.transientDensity * 14.0f * intensity;
            const float extremePullback = (estGr > 5.5f) ? (estGr - 5.5f) * 4.0f : 0.0f;
            target.mixPct = clampf(baseMix - extremePullback, 48.0f, 100.0f);
        }

        const float effectiveGr = estGr * (locks.mix ? manualValues.mixPct * 0.01f : target.mixPct * 0.01f);
        const float lufsDelta = clampf(config.targetLufs - analysis.shortTermLufs, -3.5f, 6.0f);
        target.makeupDb = clampf(effectiveGr * 0.78f + lufsDelta * 0.25f, -4.0f, 12.0f);
        target.ceilingDb = isMaster ? -1.00f : -0.3f;
    }

    // Smooth unlocked parameters using engineerSpeed
    const float tauSec = clampf(1.6f - (config.engineerSpeed / 100.0f) * 1.25f, 0.22f, 1.8f);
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
