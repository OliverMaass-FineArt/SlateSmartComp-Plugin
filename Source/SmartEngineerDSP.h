#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>

namespace slatedsp
{

enum class ProcessingMode : int
{
    IndividualTrack = 0,
    MasterBus = 1
};

struct EngineerConfig
{
    ProcessingMode mode = ProcessingMode::MasterBus;
    int subPresetIndex = 5;
    float smartIntensity = 0.85f;      // 0..1
    float engineerSpeed = 65.0f; // 10..100
    float targetLufs = -14.0f;
};

struct ParameterLocks
{
    bool threshold = false;
    bool ratio = false;
    bool attack = false;
    bool release = false;
    bool knee = false;
    bool spectralAmount = false;
    bool scHpf = false;
    bool stereoLink = false;
    bool mix = false;
    bool makeup = false;
    bool ceiling = false;
};

struct CompressorParameters
{
    float thresholdDb = -18.0f;
    float ratio = 3.0f;
    float attackMs = 22.0f;
    float releaseMs = 110.0f;
    float kneeDb = 6.0f;
    float spectralAmount = 0.55f; // 0..1
    float scHpfHz = 95.0f;
    float stereoLinkPct = 85.0f;
    float mixPct = 100.0f;
    float makeupDb = 1.5f;
    float ceilingDb = -1.00f;
};

struct AnalysisSnapshot
{
    float rmsDb = -60.0f;
    float truePeakDb = -60.0f;
    float crestFactorDb = 8.0f;
    float transientDensity = 0.0f; // 0..1
    float shortTermLufs = -24.0f;
    float subEnergyRatio = 0.25f;
    float lowMidMudRatio = 0.25f;
    float harshPresenceRatio = 0.25f;
    float airRatio = 0.25f;
    float stereoWidthRatio = 0.25f;
};

class SmartEngineerDSP
{
public:
    void prepare(double sampleRate, int maxBlockSize);
    void reset();

    AnalysisSnapshot analyzeBlock(const juce::AudioBuffer<float>& buffer,
                                  const std::array<float, 4>& spectralRatios);

    CompressorParameters computeOptimalParameters(
        const AnalysisSnapshot& analysis,
        const EngineerConfig& config,
        const CompressorParameters& manualValues,
        const ParameterLocks& locks,
        double blockDurationSec);

private:
    double fs = 48000.0;
    float shortTermPower = 1e-6f;
    float transientFast = 0.0f;
    float transientSlow = 1e-5f;

    CompressorParameters smoothedState;
};

} // namespace slatedsp
