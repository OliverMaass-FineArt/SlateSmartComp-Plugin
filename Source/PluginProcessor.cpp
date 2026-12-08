#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

SlateSmartCompAudioProcessor::SlateSmartCompAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMETERS", createParameterLayout())
{
    for (auto& a : uiBandAttenDb)
        a.store(0.0f);
}

juce::AudioProcessorValueTreeState::ParameterLayout SlateSmartCompAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        "mode", "Mode", juce::StringArray { "Individual Track", "Master Bus" }, 1));
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        "subPreset", "Engineer Profile",
        juce::StringArray { "Drum Bus", "Lead Vocal", "Kick & Sub", "Guitar & Keys", "Synth Bus",
                            "Streaming Master", "Club Master", "Transparent Master" },
        5));
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        "oversampling", "Oversampling", juce::StringArray { "1x Off", "2x HQ", "4x Mastering" }, 1));

    params.push_back(std::make_unique<juce::AudioParameterBool>("bypass", "Bypass", false));
    params.push_back(std::make_unique<juce::AudioParameterBool>("delta", "Delta Listen", false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("smartIntensity", "Smart Amount", 0.0f, 100.0f, 85.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("threshold", "Threshold", -42.0f, 0.0f, -18.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("ratio", "Ratio", 1.1f, 12.0f, 3.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("attack", "Attack", 0.5f, 80.0f, 12.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("release", "Release", 20.0f, 600.0f, 120.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("knee", "Knee", 0.0f, 18.0f, 6.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("spectral", "Spectral Balance", 0.0f, 100.0f, 55.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("scHpf", "SC HPF", 20.0f, 250.0f, 80.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("stereoLink", "Stereo Link", 0.0f, 100.0f, 85.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("mix", "Mix", 0.0f, 100.0f, 100.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("makeup", "Makeup", -12.0f, 18.0f, 2.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("ceiling", "True-Peak Ceiling", -6.0f, 0.0f, -1.00f));

    for (const auto& lockId : { "lock_threshold", "lock_ratio", "lock_attack", "lock_release",
                                "lock_knee", "lock_spectral", "lock_scHpf", "lock_stereoLink",
                                "lock_mix", "lock_makeup", "lock_ceiling" })
    {
        params.push_back(std::make_unique<juce::AudioParameterBool>(lockId, lockId, false));
    }

    return { params.begin(), params.end() };
}

void SlateSmartCompAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    currentOversamplingIdx = static_cast<int>(*apvts.getRawParameterValue("oversampling"));
    const int osOrder = currentOversamplingIdx; // 0->1x, 1->2x, 2->4x

    oversampler = std::make_unique<juce::dsp::Oversampling<float>>(
        static_cast<size_t>(getTotalNumInputChannels()),
        static_cast<size_t>(osOrder),
        juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR,
        true);
    oversampler->initProcessing(static_cast<size_t>(samplesPerBlock));

    const double osRate = sampleRate * static_cast<double>(1 << osOrder);
    const int osBlock = samplesPerBlock * (1 << osOrder);

    juce::dsp::ProcessSpec osSpec { osRate, static_cast<juce::uint32>(osBlock),
                                   static_cast<juce::uint32>(getTotalNumInputChannels()) };

    smartEngineer.prepare(sampleRate, samplesPerBlock);
    spectralBalancer.prepare(osSpec);
    truePeakLimiter.prepare(osSpec);

    lookaheadDelay.prepare(osSpec);
    const float lookaheadSamples = static_cast<float>(2.50 * 0.001 * osRate);
    lookaheadDelay.setDelay(lookaheadSamples);

    sidechainHpfL.prepare({ sampleRate, static_cast<juce::uint32>(samplesPerBlock), 1 });
    sidechainHpfR.prepare({ sampleRate, static_cast<juce::uint32>(samplesPerBlock), 1 });

    dryBuffer.setSize(getTotalNumInputChannels(), samplesPerBlock);
    compEnvelope = 0.0f;

    // Report exact latency to Ableton Live 10 for sample-accurate PDC
    const int totalLatency = static_cast<int>(std::round(oversampler->getLatencyInSamples()))
                           + static_cast<int>(std::round(2.50 * 0.001 * sampleRate));
    setLatencySamples(totalLatency);
}

void SlateSmartCompAudioProcessor::releaseResources()
{
    smartEngineer.reset();
    spectralBalancer.reset();
    truePeakLimiter.reset();
}

bool SlateSmartCompAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void SlateSmartCompAudioProcessor::updateParameterFromEngineer(const juce::String& paramId, float value)
{
    if (auto* p = apvts.getParameter(paramId))
    {
        const float norm = p->convertTo0to1(value);
        if (std::abs(p->getValue() - norm) > 0.0008f)
            p->setValueNotifyingHost(norm);
    }
}

void SlateSmartCompAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int nCh = buffer.getNumChannels();
    const int nSmp = buffer.getNumSamples();
    if (nCh == 0 || nSmp == 0)
        return;

    if (*apvts.getRawParameterValue("bypass") > 0.5f)
        return;

    dryBuffer.makeCopyOf(buffer, true);
    spectralBalancer.pushFftInputSamples(buffer, false);

    // 1. Analyze input signal & compute Smart Engineer targets
    const auto analysis = smartEngineer.analyzeBlock(buffer);
    uiInputPeakDb.store(analysis.truePeakDb);
    uiShortTermLufs.store(analysis.shortTermLufs);
    uiCrestFactorDb.store(analysis.crestFactorDb);

    slatedsp::EngineerConfig engCfg;
    engCfg.mode = (*apvts.getRawParameterValue("mode") > 0.5f)
                      ? slatedsp::ProcessingMode::MasterBus
                      : slatedsp::ProcessingMode::IndividualTrack;
    engCfg.subPresetIndex = static_cast<int>(*apvts.getRawParameterValue("subPreset"));
    engCfg.smartIntensity = *apvts.getRawParameterValue("smartIntensity") * 0.01f;
    engCfg.targetLufs = -14.0f;

    slatedsp::CompressorParameters manualVals;
    manualVals.thresholdDb    = *apvts.getRawParameterValue("threshold");
    manualVals.ratio          = *apvts.getRawParameterValue("ratio");
    manualVals.attackMs       = *apvts.getRawParameterValue("attack");
    manualVals.releaseMs      = *apvts.getRawParameterValue("release");
    manualVals.kneeDb         = *apvts.getRawParameterValue("knee");
    manualVals.spectralAmount = *apvts.getRawParameterValue("spectral") * 0.01f;
    manualVals.scHpfHz        = *apvts.getRawParameterValue("scHpf");
    manualVals.stereoLinkPct  = *apvts.getRawParameterValue("stereoLink");
    manualVals.mixPct         = *apvts.getRawParameterValue("mix");
    manualVals.makeupDb       = *apvts.getRawParameterValue("makeup");
    manualVals.ceilingDb      = *apvts.getRawParameterValue("ceiling");

    slatedsp::ParameterLocks locks;
    locks.threshold      = *apvts.getRawParameterValue("lock_threshold") > 0.5f;
    locks.ratio          = *apvts.getRawParameterValue("lock_ratio") > 0.5f;
    locks.attack         = *apvts.getRawParameterValue("lock_attack") > 0.5f;
    locks.release        = *apvts.getRawParameterValue("lock_release") > 0.5f;
    locks.knee           = *apvts.getRawParameterValue("lock_knee") > 0.5f;
    locks.spectralAmount = *apvts.getRawParameterValue("lock_spectral") > 0.5f;
    locks.scHpf          = *apvts.getRawParameterValue("lock_scHpf") > 0.5f;
    locks.stereoLink     = *apvts.getRawParameterValue("lock_stereoLink") > 0.5f;
    locks.mix            = *apvts.getRawParameterValue("lock_mix") > 0.5f;
    locks.makeup         = *apvts.getRawParameterValue("lock_makeup") > 0.5f;
    locks.ceiling        = *apvts.getRawParameterValue("lock_ceiling") > 0.5f;

    const double blockSec = static_cast<double>(nSmp) / std::max(getSampleRate(), 8000.0);
    const auto active = smartEngineer.computeOptimalParameters(analysis, engCfg, manualVals, locks, blockSec);

    if (!locks.threshold)      updateParameterFromEngineer("threshold", active.thresholdDb);
    if (!locks.ratio)          updateParameterFromEngineer("ratio", active.ratio);
    if (!locks.attack)         updateParameterFromEngineer("attack", active.attackMs);
    if (!locks.release)        updateParameterFromEngineer("release", active.releaseMs);
    if (!locks.knee)           updateParameterFromEngineer("knee", active.kneeDb);
    if (!locks.spectralAmount) updateParameterFromEngineer("spectral", active.spectralAmount * 100.0f);
    if (!locks.scHpf)          updateParameterFromEngineer("scHpf", active.scHpfHz);
    if (!locks.stereoLink)     updateParameterFromEngineer("stereoLink", active.stereoLinkPct);
    if (!locks.mix)            updateParameterFromEngineer("mix", active.mixPct);
    if (!locks.makeup)         updateParameterFromEngineer("makeup", active.makeupDb);
    if (!locks.ceiling)        updateParameterFromEngineer("ceiling", active.ceilingDb);

    // 2. Oversampled DSP Stage: 4-Band Spectral Balancer + Lookahead Broadband Comp + True-Peak Limiter
    juce::dsp::AudioBlock<float> baseBlock(buffer);
    auto osBlock = oversampler->processSamplesUp(baseBlock);
    const int osSamples = static_cast<int>(osBlock.getNumSamples());
    const int osCh = static_cast<int>(osBlock.getNumChannels());

    std::vector<float*> osPtrs(static_cast<size_t>(osCh));
    for (int c = 0; c < osCh; ++c)
        osPtrs[static_cast<size_t>(c)] = osBlock.getChannelPointer(static_cast<size_t>(c));

    juce::AudioBuffer<float> osBuffer(osPtrs.data(), osCh, osSamples);

    std::array<float, 4> bandAtten { 0.0f, 0.0f, 0.0f, 0.0f };
    spectralBalancer.process(osBuffer, active.spectralAmount, engCfg.mode == slatedsp::ProcessingMode::MasterBus, bandAtten);
    for (size_t b = 0; b < 4; ++b)
        uiBandAttenDb[b].store(bandAtten[b]);

    const double osRate = getSampleRate() * static_cast<double>(1 << currentOversamplingIdx);
    const float attCoeff = std::exp(-1.0f / (std::max(active.attackMs, 0.1f) * 0.001f * static_cast<float>(osRate)));
    const float relCoeff = std::exp(-1.0f / (std::max(active.releaseMs, 5.0f) * 0.001f * static_cast<float>(osRate)));
    const float makeupLin = juce::Decibels::decibelsToGain(active.makeupDb);

    float maxGrDb = 0.0f;
    const float halfKnee = active.kneeDb * 0.5f;

    for (int i = 0; i < osSamples; ++i)
    {
        float detL = std::abs(osBuffer.getSample(0, i));
        float detR = (osCh > 1) ? std::abs(osBuffer.getSample(1, i)) : detL;
        const float link = active.stereoLinkPct * 0.01f;
        const float linkedDet = link * 0.5f * (detL + detR) + (1.0f - link) * std::max(detL, detR);

        const float envTarget = linkedDet;
        const float coeff = (envTarget > compEnvelope) ? attCoeff : relCoeff;
        compEnvelope = coeff * compEnvelope + (1.0f - coeff) * envTarget;

        const float envDb = juce::Decibels::gainToDecibels(compEnvelope, -80.0f);
        const float over = envDb - active.thresholdDb;

        float grDb = 0.0f;
        if (active.kneeDb > 0.0f && over > -halfKnee && over < halfKnee)
        {
            const float x = over + halfKnee;
            grDb = -((1.0f - 1.0f / active.ratio) * (x * x)) / (2.0f * active.kneeDb);
        }
        else if (over >= halfKnee)
        {
            grDb = -over * (1.0f - 1.0f / active.ratio);
        }

        maxGrDb = std::min(maxGrDb, grDb);
        const float gain = juce::Decibels::decibelsToGain(grDb) * makeupLin;

        for (int c = 0; c < osCh; ++c)
        {
            const float delayed = lookaheadDelay.popSample(c);
            lookaheadDelay.pushSample(c, osBuffer.getSample(c, i));
            osBuffer.setSample(c, i, delayed * gain);
        }
    }

    truePeakLimiter.process(osBuffer, active.ceilingDb);
    oversampler->processSamplesDown(baseBlock);

    uiGainReductionDb.store(maxGrDb);

    // 3. Dry/Wet Blend or Delta Listen
    const bool isDelta = *apvts.getRawParameterValue("delta") > 0.5f;
    const float wetMix = active.mixPct * 0.01f;
    float outPeak = 0.0f;

    for (int c = 0; c < nCh; ++c)
    {
        float* wet = buffer.getWritePointer(c);
        const float* dry = dryBuffer.getReadPointer(c);
        for (int i = 0; i < nSmp; ++i)
        {
            wet[i] = isDelta ? (dry[i] - wet[i]) : (dry[i] * (1.0f - wetMix) + wet[i] * wetMix);
            outPeak = std::max(outPeak, std::abs(wet[i]));
        }
    }

    uiOutputPeakDb.store(juce::Decibels::gainToDecibels(outPeak, -60.0f));
    spectralBalancer.pushFftInputSamples(buffer, true);
}

juce::AudioProcessorEditor* SlateSmartCompAudioProcessor::createEditor()
{
    return new SlateSmartCompAudioProcessorEditor(*this);
}

void SlateSmartCompAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void SlateSmartCompAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState && xmlState->hasTagName(apvts.state.getType()))
        apvts.replaceState(juce::ValueTree::fromXml(*xmlState));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SlateSmartCompAudioProcessor();
}
