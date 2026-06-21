#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
PluginProcessor::PluginProcessor()
     : AudioProcessor (BusesProperties()
                     #if ! JucePlugin_IsMidiEffect
                      #if ! JucePlugin_IsSynth
                       .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      #endif
                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                     #endif
                       ),
       apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout PluginProcessor::createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    // Delay time: the slapback "distance". The classic range is short and tight.
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "delayTime", 1 }, "Time",
        NormalisableRange<float> { 20.0f, kMaxDelayMs, 0.1f }, 120.0f,
        AudioParameterFloatAttributes().withLabel ("ms")));

    // Repeats: feedback amount. 0 is a single echo; higher values build a decaying train.
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "feedback", 1 }, "Repeats",
        NormalisableRange<float> { 0.0f, 0.9f, 0.001f }, 0.25f));

    // Tone: damping of the repeats. 0 = dark/warm, 1 = bright/open.
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "tone", 1 }, "Tone",
        NormalisableRange<float> { 0.0f, 1.0f, 0.001f }, 0.4f));

    // Wobble: amount of tape-style pitch wobble on the repeats.
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "wobble", 1 }, "Wobble",
        NormalisableRange<float> { 0.0f, 1.0f, 0.001f }, 0.3f));

    // Width: how far the two echoes are spread across the stereo field.
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "width", 1 }, "Width",
        NormalisableRange<float> { 0.0f, 1.0f, 0.001f }, 0.6f));

    // Mix: dry/wet blend (equal-power).
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "mix", 1 }, "Mix",
        NormalisableRange<float> { 0.0f, 1.0f, 0.001f }, 0.35f));

    return layout;
}

PluginProcessor::~PluginProcessor()
{
}

//==============================================================================
const juce::String PluginProcessor::getName() const
{
    return JucePlugin_Name;
}

bool PluginProcessor::acceptsMidi() const
{
   #if JucePlugin_WantsMidiInput
    return true;
   #else
    return false;
   #endif
}

bool PluginProcessor::producesMidi() const
{
   #if JucePlugin_ProducesMidiOutput
    return true;
   #else
    return false;
   #endif
}

bool PluginProcessor::isMidiEffect() const
{
   #if JucePlugin_IsMidiEffect
    return true;
   #else
    return false;
   #endif
}

double PluginProcessor::getTailLengthSeconds() const
{
    // Longest delay feeding back a few times before it decays below audibility.
    return (double) kMaxDelayMs * 0.001 * 8.0;
}

int PluginProcessor::getNumPrograms()
{
    return 1;   // NB: some hosts don't cope very well if you tell them there are 0 programs,
                // so this should be at least 1, even if you're not really implementing programs.
}

int PluginProcessor::getCurrentProgram()
{
    return 0;
}

void PluginProcessor::setCurrentProgram (int index)
{
    juce::ignoreUnused (index);
}

const juce::String PluginProcessor::getProgramName (int index)
{
    juce::ignoreUnused (index);
    return {};
}

void PluginProcessor::changeProgramName (int index, const juce::String& newName)
{
    juce::ignoreUnused (index, newName);
}

//==============================================================================
void PluginProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    juce::ignoreUnused (samplesPerBlock);

    currentSampleRate = sampleRate;

    lfoDepthSamples   = (float) (kWobbleDepthMs * 0.001 * sampleRate);
    driftLimitSamples = (float) (kDriftMs * 0.001 * sampleRate);

    // Headroom above the maximum delay time so the wobble/drift read tap always stays in range.
    const double maxDelaySeconds = (double) kMaxDelayMs * 0.001 + 0.05;

    // Slightly different wobble rates (and a quarter-cycle phase offset) per channel so the
    // two echoes drift independently and the result sits wide rather than mono-in-the-middle.
    const std::array<float, kNumChannels> wobbleHz { 0.6f, 0.85f };

    for (int ch = 0; ch < kNumChannels; ++ch)
    {
        delayLines[(size_t) ch].prepare (sampleRate, maxDelaySeconds);

        dampingFilters[(size_t) ch].prepare (sampleRate);

        wobbleLFOs[(size_t) ch].prepare (sampleRate);
        wobbleLFOs[(size_t) ch].setFrequency (wobbleHz[(size_t) ch]);
        wobbleLFOs[(size_t) ch].setPhase ((float) ch * juce::MathConstants<float>::halfPi);

        saturators[(size_t) ch].setDrive (kWarmthDrive);
        saturators[(size_t) ch].setMakeup (1.0f);

        wobbleDrift[(size_t) ch].setLimit (driftLimitSamples);
        wobbleDrift[(size_t) ch].setStepSize (driftLimitSamples * 0.02f);
        wobbleDrift[(size_t) ch].reset();
    }

    delaySamplesSmoothed.reset (sampleRate, 0.05); // 50 ms ramp on delay-time changes
    delaySamplesSmoothed.setCurrentAndTargetValue (120.0f * 0.001f * (float) sampleRate);

    delayTimeParam = apvts.getRawParameterValue ("delayTime");
    feedbackParam  = apvts.getRawParameterValue ("feedback");
    toneParam      = apvts.getRawParameterValue ("tone");
    wobbleParam    = apvts.getRawParameterValue ("wobble");
    widthParam     = apvts.getRawParameterValue ("width");
    mixParam       = apvts.getRawParameterValue ("mix");
}

void PluginProcessor::releaseResources()
{
    for (auto& line : delayLines)
        line.reset();

    for (auto& filter : dampingFilters)
        filter.reset();
}

bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
  #if JucePlugin_IsMidiEffect
    juce::ignoreUnused (layouts);
    return true;
  #else
    const auto mainOut = layouts.getMainOutputChannelSet();

    if (mainOut != juce::AudioChannelSet::mono()
     && mainOut != juce::AudioChannelSet::stereo())
        return false;

   #if ! JucePlugin_IsSynth
    if (layouts.getMainInputChannelSet() != mainOut)
        return false;
   #endif

    return true;
  #endif
}

void PluginProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                     juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused (midiMessages);

    juce::ScopedNoDenormals noDenormals;
    const auto totalNumInputChannels  = getTotalNumInputChannels();
    const auto totalNumOutputChannels = getTotalNumOutputChannels();

    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    const int numSamples = buffer.getNumSamples();
    const int numOut     = juce::jmin (kNumChannels, totalNumOutputChannels);
    if (numOut <= 0)
        return;

    // --- Per-block parameter snapshot (cheap, avoids zipper from per-sample atomic loads) ---
    const float feedback = feedbackParam->load();
    const float tone     = toneParam->load();
    const float wobble   = wobbleParam->load();
    const float width    = widthParam->load();
    const float mix      = mixParam->load();

    // Tone → damping cutoff, swept exponentially so the knob feels even across its range.
    const float cutoffHz = kMinCutoffHz * std::pow (kMaxCutoffHz / kMinCutoffHz, tone);

    for (int ch = 0; ch < numOut; ++ch)
    {
        delayLines[(size_t) ch].setFeedback (feedback);
        dampingFilters[(size_t) ch].setCutoff (cutoffHz);
    }

    // Stereo placement: treat the two channel echoes as two voices spread to +/- width.
    float gL[kNumChannels], gR[kNumChannels];
    for (int ch = 0; ch < kNumChannels; ++ch)
        indie::StereoField::panGains (indie::StereoField::spreadPosition (ch, kNumChannels, width),
                                      gL[ch], gR[ch]);

    float dryGain, wetGain;
    indie::StereoField::crossfadeGains (mix, dryGain, wetGain);

    delaySamplesSmoothed.setTargetValue (delayTimeParam->load() * 0.001f * (float) currentSampleRate);

    // Input/output pointers. For mono-in / stereo-out we duplicate the single input channel.
    std::array<const float*, kNumChannels> inPtr {};
    std::array<float*, kNumChannels>       outPtr {};
    const int lastInput = juce::jmax (0, totalNumInputChannels - 1);
    for (int ch = 0; ch < numOut; ++ch)
    {
        inPtr[(size_t) ch]  = buffer.getReadPointer  (juce::jmin (ch, lastInput));
        outPtr[(size_t) ch] = buffer.getWritePointer (ch);
    }

    for (int n = 0; n < numSamples; ++n)
    {
        // Capture the dry input for every channel before we overwrite any of them (the
        // mono-duplication case aliases input 0 onto output 1).
        std::array<float, kNumChannels> dry {};
        for (int ch = 0; ch < numOut; ++ch)
            dry[(size_t) ch] = inPtr[(size_t) ch][n];

        const float baseDelay = delaySamplesSmoothed.getNextValue();

        std::array<float, kNumChannels> echo {};
        for (int ch = 0; ch < numOut; ++ch)
        {
            // Tape-style wobble: a slow sine plus a bounded random drift, scaled by the knob.
            const float lfo   = wobbleLFOs[(size_t) ch].processSample();
            const float drift = wobbleDrift[(size_t) ch].processSample (random.nextFloat() * 2.0f - 1.0f);
            const float tap   = baseDelay + (lfo * lfoDepthSamples + drift) * wobble;

            const float delayed = delayLines[(size_t) ch].readAt (tap);

            // Darken then warm the repeat; feeding the shaped signal back makes each
            // successive echo progressively darker and warmer (analog/tape character).
            const float shaped = saturators[(size_t) ch].processSample (
                                     dampingFilters[(size_t) ch].processSample (delayed));

            delayLines[(size_t) ch].write (dry[(size_t) ch], shaped);
            echo[(size_t) ch] = shaped;
        }

        if (numOut >= 2)
        {
            const float wetL = echo[0] * gL[0] + echo[1] * gL[1];
            const float wetR = echo[0] * gR[0] + echo[1] * gR[1];

            outPtr[0][n] = dry[0] * dryGain + wetL * wetGain;
            outPtr[1][n] = dry[1] * dryGain + wetR * wetGain;
        }
        else
        {
            outPtr[0][n] = dry[0] * dryGain + echo[0] * wetGain;
        }
    }
}

//==============================================================================
bool PluginProcessor::hasEditor() const
{
    return true; // (change this to false if you choose to not supply an editor)
}

juce::AudioProcessorEditor* PluginProcessor::createEditor()
{
    return new PluginEditor (*this);
}

//==============================================================================
void PluginProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void PluginProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PluginProcessor();
}
