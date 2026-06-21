#include "PluginEditor.h"

PluginEditor::PluginEditor (PluginProcessor& p)
    : AudioProcessorEditor (&p), processorRef (p)
{
    addKnob (timeKnob,    "delayTime", "Time");
    addKnob (repeatsKnob, "feedback",  "Repeats");
    addKnob (toneKnob,    "tone",      "Tone");
    addKnob (wobbleKnob,  "wobble",    "Wobble");
    addKnob (widthKnob,   "width",     "Width");
    addKnob (mixKnob,     "mix",       "Mix");

    addAndMakeVisible (inspectButton);
    inspectButton.onClick = [&] {
        if (!inspector)
        {
            inspector = std::make_unique<melatonin::Inspector> (*this);
            inspector->onClose = [this]() { inspector.reset(); };
        }

        inspector->setVisible (true);
    };

    setSize (420, 320);
}

PluginEditor::~PluginEditor()
{
}

void PluginEditor::addKnob (ParamKnob& knob, const juce::String& paramID, const juce::String& text)
{
    knob.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    knob.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 18);
    addAndMakeVisible (knob.slider);

    knob.label.setText (text, juce::dontSendNotification);
    knob.label.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (knob.label);

    knob.attachment = std::make_unique<SliderAttachment> (processorRef.apvts, paramID, knob.slider);
}

void PluginEditor::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));

    auto area = getLocalBounds().reduced (12);

    g.setColour (juce::Colours::white);
    g.setFont (18.0f);
    auto title = juce::String (PRODUCT_NAME_WITHOUT_VERSION) + " v" VERSION;
    g.drawText (title, area.removeFromTop (28), juce::Justification::centred, false);
}

void PluginEditor::resized()
{
    auto area = getLocalBounds().reduced (12);
    area.removeFromTop (28); // title (painted)

    auto knobArea = area.removeFromTop (220);

    // Two rows of three knobs.
    ParamKnob* knobs[] { &timeKnob, &repeatsKnob, &toneKnob, &wobbleKnob, &widthKnob, &mixKnob };

    const int cols = 3;
    const int rows = 2;
    const int cellW = knobArea.getWidth()  / cols;
    const int cellH = knobArea.getHeight() / rows;

    for (int i = 0; i < 6; ++i)
    {
        const int r = i / cols;
        const int c = i % cols;
        auto cell = juce::Rectangle<int> (knobArea.getX() + c * cellW,
                                          knobArea.getY() + r * cellH,
                                          cellW, cellH);

        knobs[i]->label.setBounds (cell.removeFromTop (18));
        knobs[i]->slider.setBounds (cell.reduced (6));
    }

    area.removeFromTop (10);
    inspectButton.setBounds (area.removeFromTop (30).withSizeKeepingCentre (140, 30));
}
