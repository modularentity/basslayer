#pragma once

#include "PluginProcessor.h"

// Colours and drawing for every control
class BasslayerLook final : public juce::LookAndFeel_V4
{
public:
    BasslayerLook();

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float position, float start, float end, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float position, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool, int, int, int, int, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
};

// A knob or bar that also shows how far the LFOs will move it
class Knob final : public juce::Slider
{
public:
    void setMovement (double from, double to); // in the knob's own units. Equal values show nothing
    double moveFrom = 0.0, moveTo = 0.0;
};

// The 16-step lane. Click a cell for its next value, drag to paint it along the row, right-click to clear.
class StepLane final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit StepLane (BasslayerProcessor&);

    void clear();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    enum Row { whoop, direction, slide, repeat, numRows };

    void timerCallback() override;
    juce::Rectangle<int> cell (int row, int step) const;
    bool find (juce::Point<int>, int& row, int& step) const;
    static void copyRow (int row, const basslayer::Step& from, basslayer::Step& to);
    void paintAt (int step);

    BasslayerProcessor& owner;
    basslayer::Lane shown {};
    basslayer::Step brush;
    int brushRow = -1, hoverRow = -1, hoverStep = -1, shownStep = -1;
    bool shownActive = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StepLane)
};

// The kick duck over one beat, worked out by the sound engine itself
class DuckDisplay final : public juce::Component, private juce::Timer
{
public:
    explicit DuckDisplay (BasslayerProcessor& p) : owner (p) { startTimerHz (30); }
    void paint (juce::Graphics&) override;

private:
    void timerCallback() override { repaint(); }
    BasslayerProcessor& owner;
};

// Two cycles of the sound, drawn by the sound engine. While a control moves, the shape it started from stays
// behind as a ghost, so the change is easy to see.
class WaveDisplay final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit WaveDisplay (BasslayerProcessor&);
    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;

    BasslayerProcessor& owner;
    std::vector<float> settings, wave, ghost;
    juce::uint32 lastChange = 0;
    bool showingGhost = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WaveDisplay)
};

// The whole interface at its design size. The window scales it.
class BasslayerPanel final : public juce::Component, private juce::Timer
{
public:
    static constexpr int designWidth = 1240, designHeight = 748;

    explicit BasslayerPanel (BasslayerProcessor&);
    ~BasslayerPanel() override;

    void paint (juce::Graphics&) override;

private:
    using APVTS = juce::AudioProcessorValueTreeState;
    enum class Size { normal, large, bar };

    struct Control
    {
        juce::String id;
        juce::Label label;
        std::unique_ptr<Knob> knob;
        std::unique_ptr<juce::ComboBox> box;
        std::unique_ptr<juce::ToggleButton> toggle;
        std::unique_ptr<APVTS::SliderAttachment> knobAttachment;
        std::unique_ptr<APVTS::ComboBoxAttachment> boxAttachment;
        std::unique_ptr<APVTS::ButtonAttachment> toggleAttachment;
        bool useful = true;
    };

    struct Card { juce::String title; juce::Rectangle<int> bounds; juce::Colour colour; };

    juce::Rectangle<int> addCard (const juce::String& title, juce::Rectangle<int> bounds, juce::Colour, const char* switchId = nullptr);
    void addKnob (juce::Rectangle<int> cell, const char* id, const char* name, juce::Colour, Size = Size::normal, const char* tip = "");
    void addMenu (juce::Rectangle<int>, const char* id, const char* tip = "");
    void addSwitch (juce::Rectangle<int>, const char* id, const juce::String& text, juce::Colour, const char* tip = "");
    Control& addControl (const char* id);

    void timerCallback() override;
    bool isUseful (const juce::String& id) const;
    void showMovement (Control&, const basslayer::Params&);

    void showPresetMenu();
    void stepPreset (int direction);
    void startSaving();
    void finishSaving (bool save);

    BasslayerProcessor& owner;
    BasslayerLook look;
    std::vector<Card> cards;
    std::vector<std::unique_ptr<Control>> controls;
    StepLane lane;
    DuckDisplay duck;
    WaveDisplay wave;
    juce::TextButton presetButton, previousButton { "<" }, nextButton { ">" }, saveButton { "Save" }, cancelButton { "Cancel" }, clearButton { "Clear" };
    juce::ToggleButton keepSteps { "Keep my steps when changing preset" };
    juce::TextEditor nameEditor;
    juce::TooltipWindow tooltips { this, 800 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BasslayerPanel)
};

class BasslayerEditor final : public juce::AudioProcessorEditor
{
public:
    explicit BasslayerEditor (BasslayerProcessor&);
    void resized() override;

private:
    BasslayerProcessor& owner;
    BasslayerPanel panel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BasslayerEditor)
};
