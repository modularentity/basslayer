#include "PluginEditor.h"

namespace
{
constexpr int cellW = 100, rowH = 134, titleH = 24, headerH = 44, margin = 14;
const juce::Colour background { 0xff17181b }, panel { 0xff212328 }, accent { 0xffff8a3d }, text { 0xffe6e6e6 };
}

BasslayerEditor::BasslayerEditor (BasslayerProcessor& p) : AudioProcessorEditor (p), processor (p)
{
    addRow ("Whoop", { "whoopMode", "whoopDir", "whoopDepth", "whoopTime", "whoopCurve", "whoopThr" });
    addRow ("Envelope", { "attack", "decay", "sustain", "release" });
    addRow ("Pitch and level", { "tune", "velLevel", "output" });

    setSize (margin * 2 + cellW * 6, headerH + rowH * (int) rows.size() + margin);
}

void BasslayerEditor::addRow (const juce::String& title, std::initializer_list<const char*> ids)
{
    Row row { title, {} };

    for (auto* id : ids)
    {
        auto c = std::make_unique<Control>();
        auto* param = processor.state.getParameter (id);

        c->label.setText (param->getName (32), juce::dontSendNotification);
        c->label.setJustificationType (juce::Justification::centred);
        c->label.setFont (juce::FontOptions (13.0f));
        c->label.setColour (juce::Label::textColourId, text);
        addAndMakeVisible (c->label);

        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (param))
        {
            c->box = std::make_unique<juce::ComboBox>();
            c->box->addItemList (choice->choices, 1);
            c->box->setTitle (param->getName (32));
            addAndMakeVisible (*c->box);
            c->boxAttachment = std::make_unique<APVTS::ComboBoxAttachment> (processor.state, id, *c->box);
        }
        else
        {
            c->slider = std::make_unique<juce::Slider> (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
            c->slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 84, 20);
            c->slider->setColour (juce::Slider::rotarySliderFillColourId, accent);
            c->slider->setColour (juce::Slider::thumbColourId, accent);
            c->slider->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            c->slider->setTitle (param->getName (32));
            addAndMakeVisible (*c->slider);
            c->sliderAttachment = std::make_unique<APVTS::SliderAttachment> (processor.state, id, *c->slider);
            if (param->getLabel().isNotEmpty())
                c->slider->setTextValueSuffix (" " + param->getLabel());
        }

        row.controls.push_back (std::move (c));
    }

    rows.push_back (std::move (row));
}

void BasslayerEditor::paint (juce::Graphics& g)
{
    g.fillAll (background);

    g.setColour (accent);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("BASSLAYER", margin, 0, 200, headerH, juce::Justification::centredLeft);

    g.setColour (text.withAlpha (0.6f));
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("v" JucePlugin_VersionString, getWidth() - 100 - margin, 0, 100, headerH, juce::Justification::centredRight);

    int y = headerH;

    for (auto& row : rows)
    {
        g.setColour (panel);
        g.fillRoundedRectangle (juce::Rectangle<int> (margin / 2, y, getWidth() - margin, rowH - 6).toFloat(), 6.0f);
        g.setColour (text.withAlpha (0.75f));
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (row.title, margin + 4, y + 2, 300, titleH, juce::Justification::centredLeft);
        y += rowH;
    }
}

void BasslayerEditor::resized()
{
    int y = headerH;

    for (auto& row : rows)
    {
        int x = margin;

        for (auto& c : row.controls)
        {
            juce::Rectangle<int> cell (x, y + titleH, cellW, rowH - titleH - 10);
            c->label.setBounds (cell.removeFromTop (20));

            if (c->slider != nullptr)  c->slider->setBounds (cell);
            if (c->box != nullptr)     c->box->setBounds (cell.withSizeKeepingCentre (cellW - 8, 26));

            x += cellW;
        }

        y += rowH;
    }
}
