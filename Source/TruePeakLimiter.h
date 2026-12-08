#pragma once

#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>

namespace slatedsp
{

class TruePeakLimiter
{
public:
    void prepare(const juce::dsp::ProcessSpec& spec)
    {
        limiter.prepare(spec);
        limiter.setRelease(45.0f);
        limiter.setThreshold(-1.0f);
    }

    void reset() { limiter.reset(); }

    void process(juce::AudioBuffer<float>& buffer, float ceilingDb)
    {
        limiter.setThreshold(std::clamp(ceilingDb, -6.0f, 0.0f));
        juce::dsp::AudioBlock<float> block(buffer);
        limiter.process(juce::dsp::ProcessContextReplacing<float>(block));
    }

private:
    juce::dsp::Limiter<float> limiter;
};

} // namespace slatedsp
