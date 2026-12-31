#pragma once

#include "PluginProcessor.h"

// The 16-step lane: one column per step, one row per setting. Click a cell to move to its next value.
class StepLane final : public juce::Component, private juce::Timer
{
public:
    explicit StepLane (BasslayerProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    enum Row { whoop, direction, slide, repeat, numRows };

    void timerCallback() override;
    void advance (int row, int step);
    void refresh();
    juce::Rectangle<int> column (int step) const;

    BasslayerProcessor& owner;
    std::array<std::array<juce::TextButton, basslayer::numSteps>, numRows> cells;
    int shownStep = -1;
    bool shownActive = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StepLane)
};

// A knob that also shows how far the LFOs will move it, as an arc around the outside
class Knob final : public juce::Slider
{
public:
    Knob() : juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow) {}

    void setMovement (double from, double to); // in the knob's own units. Equal values show no arc
    void paint (juce::Graphics&) override;

private:
    double moveFrom = 0.0, moveTo = 0.0;
};

// Plain interface until stage 5: one knob, menu or switch per parameter, plus the lane.
class BasslayerEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit BasslayerEditor (BasslayerProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using APVTS = juce::AudioProcessorValueTreeState;

    struct Control
    {
        juce::String id;
        bool needsTimbre = false, staysUsable = false, useful = true;
        juce::Label label;
        std::unique_ptr<Knob> slider;
        std::unique_ptr<juce::ComboBox> box;
        std::unique_ptr<juce::ToggleButton> toggle;
        std::unique_ptr<APVTS::SliderAttachment> sliderAttachment;
        std::unique_ptr<APVTS::ComboBoxAttachment> boxAttachment;
        std::unique_ptr<APVTS::ButtonAttachment> toggleAttachment;
    };

    struct Group { juce::String title; juce::Rectangle<int> bounds; std::vector<std::unique_ptr<Control>> controls; };

    void addGroup (const juce::String& title, int column, int row, std::initializer_list<const char*> ids);
    void timerCallback() override;
    void showMovement();

    BasslayerProcessor& owner;
    std::vector<Group> groups;
    StepLane lane;
    juce::ToggleButton laneOn { "Step lane on" };
    std::unique_ptr<APVTS::ButtonAttachment> laneOnAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BasslayerEditor)
};
