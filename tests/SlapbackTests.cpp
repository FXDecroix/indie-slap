#include "helpers/test_helpers.h"
#include <PluginProcessor.h>
#include <indie_shared_dsp/indie_shared_dsp.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

namespace
{
// Sets an APVTS parameter to a real (un-normalised) value.
void setParam (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float value)
{
    auto* p = apvts.getParameter (id);
    REQUIRE (p != nullptr);
    p->setValueNotifyingHost (p->convertTo0to1 (value));
}

bool isFinite (const juce::AudioBuffer<float>& buffer)
{
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            if (! std::isfinite (buffer.getSample (ch, i)))
                return false;
    return true;
}
} // namespace

//==============================================================================
// DelayLine primitive (promoted into indie_shared_dsp).
//==============================================================================
TEST_CASE ("DelayLine taps the input after the delay", "[delayline]")
{
    indie::DelayLine line;
    line.prepare (48000.0, 1.0);
    line.setFeedback (0.0f);
    line.setDelaySamples (100.0f);

    constexpr int n = 300;
    std::array<float, n> out {};
    for (int i = 0; i < n; ++i)
        out[(size_t) i] = line.processSample (i == 0 ? 1.0f : 0.0f);

    // With no feedback the impulse reappears exactly once, `delay` samples later.
    CHECK_THAT (out[100], Catch::Matchers::WithinAbs (1.0f, 1.0e-5f));

    float energyElsewhere = 0.0f;
    for (int i = 0; i < n; ++i)
        if (i != 100)
            energyElsewhere += std::abs (out[(size_t) i]);
    CHECK (energyElsewhere < 1.0e-5f);
}

TEST_CASE ("DelayLine feedback yields a decaying train of repeats", "[delayline]")
{
    indie::DelayLine line;
    line.prepare (48000.0, 1.0);
    line.setFeedback (0.5f);
    line.setDelaySamples (50.0f);

    constexpr int n = 200;
    std::array<float, n> out {};
    for (int i = 0; i < n; ++i)
        out[(size_t) i] = line.processSample (i == 0 ? 1.0f : 0.0f);

    // Repeats at 50/100/150, each half the amplitude of the previous.
    CHECK_THAT (out[50],  Catch::Matchers::WithinAbs (1.0f,  1.0e-5f));
    CHECK_THAT (out[100], Catch::Matchers::WithinAbs (0.5f,  1.0e-5f));
    CHECK_THAT (out[150], Catch::Matchers::WithinAbs (0.25f, 1.0e-5f));
}

TEST_CASE ("DelayLine is silent for silent input", "[delayline]")
{
    indie::DelayLine line;
    line.prepare (44100.0, 0.5);
    line.setFeedback (0.7f);
    line.setDelaySamples (200.0f);

    for (int i = 0; i < 1000; ++i)
        CHECK (line.processSample (0.0f) == 0.0f);
}

//==============================================================================
// Indie Slap processor behaviour.
//==============================================================================
TEST_CASE ("Indie Slap passes the dry signal through at mix = 0", "[slap]")
{
    PluginProcessor plugin;
    const double sr = 48000.0;
    const int    blockSize = 8192;
    plugin.prepareToPlay (sr, blockSize);

    setParam (plugin.apvts, "mix", 0.0f); // fully dry → output should equal input

    juce::AudioBuffer<float> buffer (2, blockSize);
    buffer.clear();
    buffer.setSample (0, 10, 1.0f);
    buffer.setSample (1, 20, -0.5f);

    juce::AudioBuffer<float> reference;
    reference.makeCopyOf (buffer);

    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);

    for (int i = 0; i < blockSize; ++i)
    {
        CHECK_THAT (buffer.getSample (0, i), Catch::Matchers::WithinAbs (reference.getSample (0, i), 1.0e-6f));
        CHECK_THAT (buffer.getSample (1, i), Catch::Matchers::WithinAbs (reference.getSample (1, i), 1.0e-6f));
    }
}

TEST_CASE ("Indie Slap produces a delayed echo of an impulse", "[slap]")
{
    PluginProcessor plugin;
    const double sr = 48000.0;
    const int    blockSize = 8192;
    plugin.prepareToPlay (sr, blockSize);

    // Fully wet, single echo, no wobble → a deterministic single tap at the default 120 ms.
    setParam (plugin.apvts, "mix", 1.0f);
    setParam (plugin.apvts, "feedback", 0.0f);
    setParam (plugin.apvts, "wobble", 0.0f);
    setParam (plugin.apvts, "delayTime", 120.0f); // matches the smoother's initial value (no ramp)

    juce::AudioBuffer<float> buffer (2, blockSize);
    buffer.clear();
    buffer.setSample (0, 0, 1.0f);
    buffer.setSample (1, 0, 1.0f);

    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);

    REQUIRE (isFinite (buffer));

    // Find the loudest sample on channel 0 — it should sit at ~120 ms.
    const int expected = (int) std::round (0.120 * sr); // 5760
    int   peakIndex = 0;
    float peakValue = 0.0f;
    for (int i = 0; i < blockSize; ++i)
    {
        const float v = std::abs (buffer.getSample (0, i));
        if (v > peakValue)
        {
            peakValue = v;
            peakIndex = i;
        }
    }

    CHECK (peakValue > 0.1f);
    CHECK (std::abs (peakIndex - expected) <= 4);
}

TEST_CASE ("Indie Slap stays bounded with heavy feedback", "[slap]")
{
    PluginProcessor plugin;
    const double sr = 48000.0;
    const int    blockSize = 4096;
    plugin.prepareToPlay (sr, blockSize);

    setParam (plugin.apvts, "mix", 1.0f);
    setParam (plugin.apvts, "feedback", 0.9f); // maximum repeats
    setParam (plugin.apvts, "delayTime", 60.0f);

    juce::MidiBuffer midi;

    for (int block = 0; block < 40; ++block)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        buffer.clear();
        if (block == 0)
        {
            buffer.setSample (0, 0, 1.0f);
            buffer.setSample (1, 0, 1.0f);
        }

        plugin.processBlock (buffer, midi);

        REQUIRE (isFinite (buffer));
        // Saturation in the feedback path keeps the train from running away.
        CHECK (buffer.getMagnitude (0, blockSize) < 4.0f);
    }
}
