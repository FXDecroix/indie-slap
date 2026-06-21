#pragma once

#include <indie_shared_dsp/indie_shared_dsp.h>
#include <juce_audio_processors/juce_audio_processors.h>

#if (MSVC)
#include "ipps.h"
#endif

class PluginProcessor : public juce::AudioProcessor
{
public:
    PluginProcessor();
    ~PluginProcessor() override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Exposed so the editor can attach controls to the parameters.
    juce::AudioProcessorValueTreeState apvts;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

private:
    //==============================================================================
    // Indie Slap — a classic slapback delay. Per channel: a fractional delay line whose
    // repeats are damped (darker) and softly saturated (warmer) inside the feedback loop,
    // with a subtle tape-style wobble modulating the read tap. The two channels' echoes
    // are then spread across the stereo field and crossfaded with the dry signal.
    static constexpr int kNumChannels = 2;

    // Tone shaping / character constants (kept here so the param mappings read clearly).
    static constexpr float kMaxDelayMs   = 300.0f; // upper bound of the delay-time param
    static constexpr float kMinCutoffHz  = 800.0f; // tone = 0 → darkest repeats
    static constexpr float kMaxCutoffHz  = 10000.0f; // tone = 1 → brightest repeats
    static constexpr float kWarmthDrive  = 1.4f;   // fixed, subtle saturation on the repeat
    static constexpr float kWobbleDepthMs = 1.5f;  // peak LFO excursion of the read tap
    static constexpr float kDriftMs      = 1.0f;   // peak slow random drift of the read tap

    std::array<indie::DelayLine, kNumChannels>      delayLines;
    std::array<indie::OnePoleFilter, kNumChannels>  dampingFilters;
    std::array<indie::SaturationStage, kNumChannels> saturators;
    std::array<indie::SineLFO, kNumChannels>        wobbleLFOs;
    std::array<indie::RandomWalk, kNumChannels>     wobbleDrift;

    juce::SmoothedValue<float> delaySamplesSmoothed; // ramps delay time to avoid zipper/clicks
    juce::Random random;                             // bipolar noise source for the drift walk

    double currentSampleRate  = 44100.0;
    float  lfoDepthSamples    = 0.0f;
    float  driftLimitSamples  = 0.0f;

    std::atomic<float>* delayTimeParam = nullptr; // milliseconds
    std::atomic<float>* feedbackParam  = nullptr; // 0..1 repeat amount
    std::atomic<float>* toneParam      = nullptr; // 0 = dark, 1 = bright
    std::atomic<float>* wobbleParam    = nullptr; // 0..1 wobble amount
    std::atomic<float>* widthParam     = nullptr; // 0..1 stereo spread
    std::atomic<float>* mixParam       = nullptr; // 0 = dry, 1 = wet

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};
