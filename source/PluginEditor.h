#pragma once

#include "PluginProcessor.h"

// Plain stage 1 interface: one knob or menu per parameter.
class BasslayerEditor final : public juce::AudioProcessorEditor
{
public:
    explicit BasslayerEditor (BasslayerProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using APVTS = juce::AudioProcessorValueTreeState;

    struct Control
    {
        juce::Label label;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::ComboBox> box;
        std::unique_ptr<APVTS::SliderAttachment> sliderAttachment;
        std::unique_ptr<APVTS::ComboBoxAttachment> boxAttachment;
    };

    struct Row { juce::String title; std::vector<std::unique_ptr<Control>> controls; };

    void addRow (const juce::String& title, std::initializer_list<const char*> ids);

    BasslayerProcessor& processor;
    std::vector<Row> rows;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BasslayerEditor)
};
