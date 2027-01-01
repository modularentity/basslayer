#include "PluginEditor.h"
#include "Presets.h"
#include "WaveShape.h"

namespace colours
{
const juce::Colour background { 0xff141518 }, card { 0xff1e2025 }, well { 0xff2b2e35 }, outline { 0xff3a3e47 },
                   text { 0xffe8e8ea }, quiet { 0xff9a9da6 },
                   orange { 0xffff8a3d }, purple { 0xffd07aff }, yellow { 0xffffd25a }, pink { 0xffff7aa8 },
                   blue { 0xff62a8ff }, red { 0xffff6b5e }, grey { 0xffb4b9c8 }, green { 0xff8fdc6a }, cyan { 0xff9fe8ff }, teal { 0xff3fd7c0 };
}

namespace
{
constexpr int laneLabelW = 74, laneNumberH = 17, laneRowH = 25;

const char* const rowNames[] = { "Whoop", "Direction", "Slide", "Repeat" };
const juce::Identifier scaleProperty { "uiScale" };

// Short, readable numbers: 4319.21 Hz becomes 4.32 kHz
juce::String tidy (double v, const juce::String& unit)
{
    if (unit == "Hz")   return v >= 1000.0 ? juce::String (v / 1000.0, v < 10000.0 ? 2 : 1) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz";
    if (unit == "ms")   return v < 10.0 ? juce::String (v, 1) + " ms" : juce::String (juce::roundToInt (v)) + " ms";
    if (unit == "%")    return std::abs (v) < 9.95 && std::abs (v - std::round (v)) > 0.04 ? juce::String (v, 1) + "%" : juce::String (juce::roundToInt (v)) + "%";
    if (unit == "x")    return "x" + juce::String (juce::roundToInt (v));
    if (unit == "dB" || unit == "st" || unit == "cents" || unit == "bits") return juce::String (v, 1) + " " + unit;
    return std::abs (v - std::round (v)) < 0.001 ? juce::String (juce::roundToInt (v)) : juce::String (v, 2);
}

// Accepts typed values such as 4.3k, 4300 or x8
double untidy (const juce::String& typed)
{
    const auto value = typed.retainCharacters ("0123456789.-").getDoubleValue();
    return typed.containsIgnoreCase ("k") ? value * 1000.0 : value;
}
}

//==============================================================================
BasslayerLook::BasslayerLook()
{
    using namespace colours;
    setColour (juce::ResizableWindow::backgroundColourId, background);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff24272d));
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::headerTextColourId, orange);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, orange);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::black);
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::arrowColourId, quiet);
    setColour (juce::ToggleButton::textColourId, text);
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextEditor::backgroundColourId, well);
    setColour (juce::TextEditor::textColourId, text);
    setColour (juce::TextEditor::outlineColourId, orange);
    setColour (juce::TextEditor::focusedOutlineColourId, orange);
    setColour (juce::TextEditor::highlightColourId, orange.withAlpha (0.5f));
    setColour (juce::CaretComponent::caretColourId, text);
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff33373f));
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::TooltipWindow::outlineColourId, outline);
    setColour (juce::Slider::textBoxTextColourId, text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
}

void BasslayerLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float position, float start, float end, juce::Slider& s)
{
    const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
    const auto centre = area.getCentre();
    const auto small = (bool) s.getProperties().getWithDefault ("small", false);
    const auto radius = juce::jmin (small ? 21.0f : 100.0f, juce::jmin (area.getWidth(), area.getHeight()) / 2.0f - 5.0f);
    const auto thickness = radius > 20.0f ? 5.0f : 4.0f;
    const auto colour = s.findColour (juce::Slider::rotarySliderFillColourId);
    const auto stroke = juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    // Knobs that go both ways fill from the middle
    const auto range = s.getRange();
    const auto zero = range.getStart() < 0.0 && range.getEnd() > 0.0 ? (float) s.valueToProportionOfLength (0.0) : 0.0f;
    const auto angle = [&] (float p) { return start + p * (end - start); };

    juce::Path track, value;
    track.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, start, end, true);
    g.setColour (colours::well.brighter (0.15f));
    g.strokePath (track, stroke);

    if (std::abs (position - zero) > 0.002f)
    {
        value.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, angle (juce::jmin (zero, position)), angle (juce::jmax (zero, position)), true);
        g.setColour (colour);
        g.strokePath (value, stroke);
    }

    g.setColour (colours::well);
    g.fillEllipse (juce::Rectangle<float> ((radius - thickness) * 2.0f, (radius - thickness) * 2.0f).withCentre (centre));

    juce::Path pointer;
    pointer.addRoundedRectangle (-1.25f, -(radius - thickness) + 2.0f, 2.5f, (radius - thickness) * 0.5f, 1.2f);
    g.setColour (colours::text);
    g.fillPath (pointer, juce::AffineTransform::rotation (angle (position)).translated (centre));

    if (auto* knob = dynamic_cast<Knob*> (&s); knob != nullptr && knob->moveTo - knob->moveFrom > 1.0e-6)
    {
        const auto place = [&] (double v) { return angle ((float) s.valueToProportionOfLength (juce::jlimit (range.getStart(), range.getEnd(), v))); };
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, radius + thickness * 0.5f + 2.0f, radius + thickness * 0.5f + 2.0f, 0.0f, place (knob->moveFrom), place (knob->moveTo), true);
        g.setColour (colours::teal);
        g.strokePath (arc, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

void BasslayerLook::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float position, float, float, juce::Slider::SliderStyle, juce::Slider& s)
{
    const auto bar = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).withSizeKeepingCentre (22.0f, (float) h);
    g.setColour (colours::well);
    g.fillRoundedRectangle (bar, 4.0f);

    if (s.getValue() > s.getMinimum())
    {
        g.setColour (s.findColour (juce::Slider::rotarySliderFillColourId));
        g.fillRoundedRectangle (bar.withTop (juce::jmin (position, bar.getBottom() - 4.0f)), 4.0f);
    }
}

void BasslayerLook::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    const auto on = b.getToggleState();
    const auto pill = juce::Rectangle<float> (0.0f, 0.0f, 28.0f, 15.0f).withCentre ({ 15.0f, (float) b.getHeight() / 2.0f });
    const auto colour = b.findColour (juce::ToggleButton::tickColourId);

    g.setColour (on ? colour : colours::well.brighter (over ? 0.3f : 0.15f));
    g.fillRoundedRectangle (pill, 7.5f);
    g.setColour (on ? juce::Colours::black.withAlpha (0.8f) : colours::quiet);
    g.fillEllipse (juce::Rectangle<float> (11.0f, 11.0f).withCentre ({ on ? pill.getRight() - 7.5f : pill.getX() + 7.5f, pill.getCentreY() }));

    g.setColour (b.findColour (juce::ToggleButton::textColourId).withMultipliedAlpha (on ? 1.0f : 0.75f));
    g.setFont (b.getProperties().contains ("heading") ? juce::FontOptions (13.0f, juce::Font::bold) : juce::FontOptions (12.5f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft (35), juce::Justification::centredLeft, 1);
}

void BasslayerLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    const auto area = b.getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (colours::well.brighter (down ? 0.35f : over ? 0.2f : 0.0f));
    g.fillRoundedRectangle (area, 5.0f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (area, 5.0f, 1.0f);
}

void BasslayerLook::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto area = juce::Rectangle<int> (w, h).toFloat().reduced (0.5f);
    g.setColour (colours::well.brighter (box.isMouseOver (true) ? 0.2f : 0.0f));
    g.fillRoundedRectangle (area, 5.0f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (area, 5.0f, 1.0f);

    juce::Path arrow;
    const auto cx = (float) w - 11.0f, cy = (float) h / 2.0f;
    arrow.startNewSubPath (cx - 3.5f, cy - 1.8f);
    arrow.lineTo (cx, cy + 1.8f);
    arrow.lineTo (cx + 3.5f, cy - 1.8f);
    g.setColour (colours::quiet);
    g.strokePath (arrow, juce::PathStrokeType (1.6f));
}

void BasslayerLook::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (4, 0, box.getWidth() - 21, box.getHeight());
    label.setFont (getComboBoxFont (box));
}

juce::Font BasslayerLook::getComboBoxFont (juce::ComboBox&)            { return juce::FontOptions (12.5f); }
juce::Font BasslayerLook::getTextButtonFont (juce::TextButton&, int)   { return juce::FontOptions (13.0f); }

juce::Label* BasslayerLook::createSliderTextBox (juce::Slider& s)
{
    auto* label = LookAndFeel_V4::createSliderTextBox (s);
    label->setFont (juce::FontOptions (12.5f));
    label->setColour (juce::Label::textWhenEditingColourId, colours::text);
    label->setColour (juce::Label::backgroundWhenEditingColourId, colours::well);
    return label;
}

void Knob::setMovement (double from, double to)
{
    if (std::abs (from - moveFrom) > 1.0e-6 || std::abs (to - moveTo) > 1.0e-6)
    {
        moveFrom = from;
        moveTo = to;
        repaint();
    }
}

//==============================================================================
StepLane::StepLane (BasslayerProcessor& p) : owner (p)
{
    setTitle ("Step lane");
    timerCallback();
    startTimerHz (30);
}

void StepLane::timerCallback()
{
    basslayer::Lane now;

    for (int i = 0; i < basslayer::numSteps; ++i)
        now[(size_t) i] = owner.getStep (i);

    const auto step = owner.getPlayingStep();
    const auto active = owner.state.getRawParameterValue ("laneOn")->load() > 0.5f;

    if (now != shown || step != shownStep || active != shownActive)
    {
        shown = now;
        shownStep = step;
        shownActive = active;
        repaint();
    }
}

void StepLane::clear()
{
    for (int i = 0; i < basslayer::numSteps; ++i)
        owner.setStep (i, {});

    timerCallback();
}

juce::Rectangle<int> StepLane::cell (int row, int step) const
{
    const auto w = getWidth() - laneLabelW;
    const auto x0 = laneLabelW + w * step / basslayer::numSteps, x1 = laneLabelW + w * (step + 1) / basslayer::numSteps;
    return juce::Rectangle<int> (x0, laneNumberH + row * laneRowH, x1 - x0, laneRowH).reduced (1);
}

bool StepLane::find (juce::Point<int> position, int& row, int& step) const
{
    row = (position.y - laneNumberH) / laneRowH;
    step = (position.x - laneLabelW) * basslayer::numSteps / juce::jmax (1, getWidth() - laneLabelW);
    return position.y >= laneNumberH && row < numRows && position.x >= laneLabelW && step < basslayer::numSteps;
}

void StepLane::copyRow (int row, const basslayer::Step& from, basslayer::Step& to)
{
    if (row == whoop)      to.whoop = from.whoop;
    if (row == direction)  to.rise = from.rise;
    if (row == slide)      to.slide = from.slide;
    if (row == repeat)     to.repeat = from.repeat;
}

void StepLane::paintAt (int step)
{
    const auto before = owner.getStep (step);
    auto after = before;
    copyRow (brushRow, brush, after);

    if (! (after == before))
    {
        owner.setStep (step, after);
        timerCallback();
    }
}

void StepLane::mouseDown (const juce::MouseEvent& e)
{
    int row, step;
    brushRow = -1;

    if (! find (e.getPosition(), row, step))
        return;

    const auto s = owner.getStep (step);
    brush = {};

    if (! e.mods.isPopupMenu())
    {
        brush.whoop = (s.whoop + 1) % 3;
        brush.rise = ! s.rise;
        brush.slide = ! s.slide;
        brush.repeat = s.repeat % 4 + 1;
    }

    brushRow = row;
    paintAt (step);
}

void StepLane::mouseDrag (const juce::MouseEvent& e)
{
    int row, step;

    if (brushRow >= 0 && find (e.getPosition().withY (laneNumberH + 1), row, step))
        paintAt (step);
}

void StepLane::mouseMove (const juce::MouseEvent& e)
{
    int row, step;

    if (! find (e.getPosition(), row, step))
        row = step = -1;

    if (row != hoverRow || step != hoverStep)
    {
        hoverRow = row;
        hoverStep = step;
        repaint();
    }
}

void StepLane::mouseExit (const juce::MouseEvent&)
{
    hoverRow = hoverStep = -1;
    repaint();
}

void StepLane::paint (juce::Graphics& g)
{
    const auto fade = shownActive ? 1.0f : 0.4f;
    const auto dark = juce::Colours::black.withAlpha (0.85f);

    for (int i = 0; i < basslayer::numSteps; ++i)
    {
        const auto number = cell (0, i).withY (0).withHeight (laneNumberH - 2);

        if (i == shownStep)
        {
            g.setColour (colours::orange);
            g.fillRoundedRectangle (number.toFloat(), 3.0f);
        }

        g.setColour (i == shownStep ? juce::Colours::black : i % 4 == 0 ? colours::text : colours::quiet.withAlpha (0.7f));
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (juce::String (i + 1), number, juce::Justification::centred);

        const auto& s = shown[(size_t) i];

        for (int row = 0; row < numRows; ++row)
        {
            auto fill = i % 8 < 4 ? colours::well : colours::well.brighter (0.06f); // beats read as groups of four
            auto ink = colours::quiet.withAlpha (0.45f);
            juce::String label;

            if (row == whoop)
            {
                label = s.whoop == 0 ? "" : s.whoop == 1 ? "Half" : "Full";
                if (s.whoop > 0) { fill = colours::purple.withAlpha (s.whoop == 1 ? 0.55f : 1.0f); ink = dark; }
            }
            else if (row == direction) // only matters on a step that whoops
            {
                label = s.whoop == 0 && ! s.rise ? "" : s.rise ? "Rise" : "Drop";
                if (s.whoop > 0) { fill = colours::purple.withAlpha (0.3f); ink = colours::text; }
            }
            else if (row == slide) // a repeating step ignores slide
            {
                label = s.slide ? "Slide" : "";
                if (s.slide) { fill = colours::yellow.withAlpha (s.repeat > 1 ? 0.25f : 1.0f); ink = s.repeat > 1 ? colours::quiet : dark; }
            }
            else
            {
                label = s.repeat > 1 ? "x" + juce::String (s.repeat) : "";
                if (s.repeat > 1) { fill = colours::pink; ink = dark; }
            }

            const auto area = cell (row, i).toFloat();
            g.setColour (fill.withMultipliedAlpha (fade));
            g.fillRoundedRectangle (area, 4.0f);

            if (row == hoverRow && i == hoverStep)
            {
                g.setColour (colours::text.withAlpha (0.6f));
                g.drawRoundedRectangle (area.reduced (0.5f), 4.0f, 1.0f);
            }

            g.setColour (ink.withMultipliedAlpha (fade));
            g.setFont (juce::FontOptions (12.5f));
            g.drawText (label, area, juce::Justification::centred);
        }
    }

    g.setColour (colours::text.withMultipliedAlpha (fade));
    g.setFont (juce::FontOptions (12.5f));

    for (int row = 0; row < numRows; ++row)
        g.drawText (rowNames[row], 0, laneNumberH + row * laneRowH, laneLabelW - 6, laneRowH, juce::Justification::centredLeft);
}

//==============================================================================
void DuckDisplay::paint (juce::Graphics& g)
{
    auto p = owner.readParams();
    const auto active = p.duckOn;
    p.duckOn = true;

    const auto area = getLocalBounds().toFloat();
    g.setColour (colours::well.withAlpha (0.6f));
    g.fillRoundedRectangle (area, 5.0f);

    const auto bpm = (double) owner.getLastBpm();

    const auto plot = area.reduced (5.0f, 6.0f);
    const auto curve = [&] (double depthDb)
    {
        juce::Path path;
        const auto points = (int) plot.getWidth();

        for (int i = 0; i <= points; ++i)
        {
            const auto amount = basslayer::duckAmount (p, { true, juce::jmin (0.99999, (double) i / points), bpm, 0.0 });
            const auto level = (float) std::pow (10.0, -depthDb * amount / 40.0); // half-height is about -12 dB
            const auto point = juce::Point<float> (plot.getX() + (float) i, plot.getBottom() - level * plot.getHeight());
            if (i == 0) path.startNewSubPath (point); else path.lineTo (point);
        }

        return path;
    };

    const auto strength = active ? 1.0f : 0.35f;
    const auto low = curve (p.duckDepthDb);
    auto fill = low;
    fill.lineTo (plot.getBottomRight());
    fill.lineTo (plot.getBottomLeft());
    fill.closeSubPath();
    g.setColour (colours::green.withAlpha (0.18f * strength));
    g.fillPath (fill);

    if (p.timbre.on)
    {
        g.setColour (colours::green.withAlpha (0.4f * strength));
        g.strokePath (curve (p.timbre.duckHighDb), juce::PathStrokeType (1.2f));
    }

    g.setColour (colours::green.withAlpha (strength));
    g.strokePath (low, juce::PathStrokeType (2.0f));

    if (const auto beat = owner.getBeatPosition(); beat >= 0.0f)
    {
        g.setColour (colours::text.withAlpha (0.7f));
        g.fillRect (plot.getX() + beat * plot.getWidth(), plot.getY(), 1.2f, plot.getHeight());
    }
}

//==============================================================================
WaveDisplay::WaveDisplay (BasslayerProcessor& p) : owner (p)
{
    setTooltip ("Two cycles of the sound as a note strikes. The faint line is the shape before your last change.");
    timerCallback();
    startTimerHz (20);
}

void WaveDisplay::timerCallback()
{
    // Everything that shapes the wave. Anything else can move without drawing it again.
    const auto p = owner.readParams();
    const auto& t = p.timbre;
    const std::vector<float> now { (float) owner.getLastNote(), (float) p.wave, (float) t.on, t.driveDb, t.asymmetry, t.fold, t.follow, t.clean, t.toneHz,
                                   (float) t.gentleTone, t.harmonics[0], t.harmonics[1], t.harmonics[2], t.harmonics[3], t.fmAmount,
                                   (float) t.fmRatio, t.crush, t.crushBits, (float) t.crushRate, t.crushLowHz, t.crushHighHz, t.topShelfDb,
                                   t.topHz, (float) t.filterMode, t.cutoffHz, t.resonance, (float) t.keyTrack, t.trackHarmonic };
    const auto time = juce::Time::getMillisecondCounter();
    constexpr juce::uint32 ghostMs = 1500;

    if (now != settings)
    {
        // A new note redraws the wave, but only a change of sound leaves a ghost
        const auto sameNote = ! settings.empty() && std::abs (settings[0] - now[0]) < 0.5f;

        if (! showingGhost && sameNote)
        {
            ghost = wave;
            showingGhost = true;
        }

        if (! sameNote)
            showingGhost = false;

        settings = now;
        lastChange = time;
        wave = basslayer::renderWaveShape (p, owner.getLastNote());
        repaint();
    }
    else if (showingGhost && time - lastChange > ghostMs)
    {
        showingGhost = false;
        repaint();
    }
}

void WaveDisplay::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setColour (colours::well.withAlpha (0.6f));
    g.fillRoundedRectangle (area, 5.0f);

    const auto plot = area.reduced (5.0f, 7.0f);
    g.setColour (colours::outline);
    g.fillRect (plot.withHeight (1.0f).withCentre (plot.getCentre()));
    g.fillRect (plot.withWidth (1.0f).withCentre (plot.getCentre()));

    // Scaled to fill the height, because this is about shape, not level
    const auto line = [&plot] (const std::vector<float>& x)
    {
        juce::Path path;
        float top = 1.0e-4f;

        for (auto v : x)
            top = juce::jmax (top, std::abs (v));

        for (size_t i = 0; i < x.size(); ++i)
        {
            const juce::Point<float> point (plot.getX() + plot.getWidth() * (float) i / (float) juce::jmax<size_t> (1, x.size() - 1),
                                            plot.getCentreY() - 0.5f * plot.getHeight() * x[i] / top);
            if (i == 0) path.startNewSubPath (point); else path.lineTo (point);
        }

        return path;
    };

    if (showingGhost)
    {
        g.setColour (colours::quiet.withAlpha (0.55f));
        g.strokePath (line (ghost), juce::PathStrokeType (1.3f));
    }

    g.setColour (colours::orange);
    g.strokePath (line (wave), juce::PathStrokeType (1.8f, juce::PathStrokeType::curved));
}

//==============================================================================
BasslayerPanel::BasslayerPanel (BasslayerProcessor& p) : owner (p), lane (p), duck (p), wave (p)
{
    using namespace colours;
    setLookAndFeel (&look);
    setSize (designWidth, designHeight);

    // Header
    addAndMakeVisible (previousButton);
    addAndMakeVisible (presetButton);
    addAndMakeVisible (nextButton);
    addAndMakeVisible (saveButton);
    addChildComponent (nameEditor);
    addChildComponent (cancelButton);

    previousButton.setBounds (408, 9, 28, 28);
    presetButton.setBounds (440, 9, 300, 28);
    nextButton.setBounds (744, 9, 28, 28);
    saveButton.setBounds (780, 9, 64, 28);
    cancelButton.setBounds (848, 9, 70, 28);
    nameEditor.setBounds (440, 9, 300, 28);
    nameEditor.setFont (juce::FontOptions (14.0f));
    nameEditor.setIndents (8, 5);
    previousButton.setTitle ("Previous preset");
    nextButton.setTitle ("Next preset");

    presetButton.onClick = [this] { showPresetMenu(); };
    previousButton.onClick = [this] { stepPreset (-1); };
    nextButton.onClick = [this] { stepPreset (1); };
    saveButton.onClick = [this] { if (nameEditor.isVisible()) finishSaving (true); else startSaving(); };
    cancelButton.onClick = [this] { finishSaving (false); };
    nameEditor.onReturnKey = [this] { finishSaving (true); };
    nameEditor.onEscapeKey = [this] { finishSaving (false); };

    // Step lane
    constexpr int margin = 10, gap = 8, laneTop = 46, laneH = 152;
    addCard ({}, { margin, laneTop, designWidth - 2 * margin, laneH }, orange);
    addSwitch ({ margin + 10, laneTop + 5, 130, 22 }, "laneOn", "Step lane", orange, "Each note takes the settings of its nearest step. Works while Live is playing.");
    controls.back()->toggle->getProperties().set ("heading", true);
    addAndMakeVisible (keepSteps);
    keepSteps.setBounds (designWidth - 360, laneTop + 5, 268, 22);
    keepSteps.setColour (juce::ToggleButton::tickColourId, orange);
    keepSteps.setToggleState (owner.getKeepSteps(), juce::dontSendNotification);
    keepSteps.onClick = [this] { owner.setKeepSteps (keepSteps.getToggleState()); };
    addAndMakeVisible (clearButton);
    clearButton.setBounds (designWidth - margin - 72, laneTop + 5, 62, 22);
    clearButton.onClick = [this] { lane.clear(); };
    addAndMakeVisible (lane);
    lane.setBounds (margin + 12, laneTop + 31, designWidth - 2 * margin - 22, laneNumberH + 4 * laneRowH);

    // Four rows of cards. Widths are shares of the row.
    constexpr int cardH = 127;
    int y = laneTop + laneH + gap;
    float x = (float) margin;
    float unit = 1.0f;

    const auto row = [&] (float units, int numCards) { x = (float) margin; unit = ((float) (designWidth - 2 * margin) - (float) ((numCards - 1) * gap)) / units; };
    const auto next = [&] (float units)
    {
        const juce::Rectangle<int> r (juce::roundToInt (x), y, juce::roundToInt (units * unit), cardH);
        x += units * unit + (float) gap;
        return r;
    };
    const auto split = [] (juce::Rectangle<int>& r, int parts) { return r.removeFromLeft (r.getWidth() / parts); };

    // Row 1: what a note does
    row (15.2f, 4);
    {
        auto r = addCard ("Whoop", next (5.2f), purple);
        auto menus = r.removeFromLeft (r.getWidth() * 12 / 52).reduced (4, 0);
        addMenu (menus.withTrimmedTop (16).withHeight (24), "whoopMode", "Which notes whoop, when the step lane is off");
        addMenu (menus.withTrimmedTop (48).withHeight (24), "whoopDir", "Drop starts above the note and falls. Rise starts below.");
        addKnob (split (r, 4), "whoopDepth", "Depth", purple, Size::large);
        addKnob (split (r, 3), "whoopTime", "Time", purple);
        addKnob (split (r, 2), "whoopCurve", "Curve", purple, Size::normal, "Low is an even glide. High is a sharp move with a long tail.");
        addKnob (r, "whoopThr", "Velocity", purple, Size::normal, "In Velocity mode, notes this loud or louder whoop");
    }
    {
        auto r = addCard ("Envelope", next (4.0f), grey);
        addKnob (split (r, 4), "attack", "Attack", grey);
        addKnob (split (r, 3), "decay", "Decay", grey);
        addKnob (split (r, 2), "sustain", "Sustain", grey);
        addKnob (r, "release", "Release", grey);
    }
    {
        auto r = addCard ("Slide and ratchet", next (3.0f), yellow);
        addKnob (split (r, 3), "slideTime", "Slide time", yellow);
        addKnob (split (r, 2), "ratGate", "Hit length", pink, Size::normal, "Length of each ratchet hit");
        addKnob (r, "ratFade", "Hit fade", pink, Size::normal, "How much quieter later ratchet hits get");
    }
    {
        auto r = addCard ("Output", next (3.0f), orange);
        addKnob (split (r, 3), "tune", "Tune", orange, Size::normal, "Not changed by presets. -9.5 cents turns 55 Hz into 54.7 Hz.");
        addKnob (split (r, 2), "velLevel", "Vel to level", orange, Size::normal, "How much quieter soft notes are");
        addKnob (r, "output", "Level", orange, Size::large);
    }

    // Row 2: harmonics
    y += cardH + gap;
    row (15.6f, 4);
    {
        const auto bounds = next (2.7f);
        auto r = addCard ("Wave", bounds, orange);
        addMenu ({ bounds.getRight() - 112, bounds.getY() + 4, 104, 20 }, "wave", "The wave everything starts from, with Timbre on or off. A change applies from the next note.");
        addAndMakeVisible (wave);
        wave.setBounds (r.reduced (5, 3));
    }
    {
        const auto bounds = next (6.5f);
        auto r = addCard ("Timbre", bounds, orange, "timbreOn");
        addMenu ({ bounds.getRight() - 80, bounds.getY() + 4, 72, 20 }, "toneSlope", "Slope of Tone. 12 dB is softer and adds no ring of its own.");
        addKnob (split (r, 6), "drive", "Drive", orange, Size::large, "Pushes the wave towards a square: odd harmonics only");
        addKnob (split (r, 5), "follow", "Follow", orange, Size::normal, "How far the drive falls as the note fades");
        addKnob (split (r, 4), "asym", "Asymmetry", orange, Size::normal, "Makes the wave lopsided and a little saw-like, by adding even harmonics. Strongest at moderate drive.");
        addKnob (split (r, 3), "fold", "Fold", orange, Size::normal, "Folds the peaks back on themselves, for a hollow, metallic edge");
        addKnob (split (r, 2), "clean", "Clean sine", orange, Size::normal, "Fattens the fundamental, which also makes the sound less bright");
        addKnob (r, "tone", "Tone", orange, Size::large, "Low-pass before the filter. Raise it to hear the filter open.");
    }
    {
        auto r = addCard ("Harmonics", next (2.7f), orange);
        addKnob (split (r, 4), "h2", "2nd", orange, Size::bar, "For a saw-like wave, keep Drive low and try 83, 55, 42 and 33%");
        addKnob (split (r, 3), "h3", "3rd", orange, Size::bar);
        addKnob (split (r, 2), "h4", "4th", orange, Size::bar);
        addKnob (r, "h5", "5th", orange, Size::bar);
    }
    {
        auto r = addCard ("FM", next (3.7f), orange);
        addKnob (split (r, 4), "fmAmt", "Amount", orange);
        addKnob (split (r, 3), "fmRatio", "Ratio", orange);
        addKnob (split (r, 2), "fmDecay", "Decay", orange);
        addKnob (r, "fmSus", "Sustain", orange);
    }

    // Row 3: filter and movement
    y += cardH + gap;
    row (17.4f, 5);
    {
        auto r = addCard ("Filter", next (4.4f), blue);
        auto left = r.removeFromLeft (r.getWidth() * 13 / 44).reduced (4, 0);
        addMenu (left.withTrimmedTop (16).withHeight (24), "filterMode");
        addSwitch (left.withTrimmedTop (48).withHeight (24).withTrimmedRight (-10), "filterTrack", "Key track", blue, "The cutoff follows the note, so the peak rings in key");
        addKnob (split (r, 3), "filterCut", "Cutoff", blue, Size::large);
        addKnob (split (r, 2), "filterRes", "Resonance", blue, Size::large);
        addKnob (r, "filterHarm", "Harmonic", blue, Size::normal, "With Key track on, the cutoff is this many times the note's pitch");
    }
    for (const auto* lfo : { "lfo1", "lfo2" })
    {
        const juce::String id (lfo);
        auto r = addCard (id == "lfo1" ? "LFO 1" : "LFO 2", next (2.2f), teal);
        auto menus = r.removeFromLeft (r.getWidth() * 11 / 22).reduced (4, 0);
        addMenu (menus.withTrimmedTop (4).withHeight (24), (id + "Target").toRawUTF8(), "What the LFO moves. A teal arc shows how far.");
        addMenu (menus.withTrimmedTop (34).withHeight (24), (id + "Shape").toRawUTF8());
        addMenu (menus.withTrimmedTop (64).withHeight (24), (id + "Rate").toRawUTF8());
        addKnob (r, (id + "Depth").toRawUTF8(), "Depth", teal, Size::large, "Negative flips the movement");
    }
    {
        auto r = addCard ("Crush", next (5.0f), red);
        addKnob (split (r, 5), "crush", "Level", red, Size::large, "Bitcrushed grit on top of the bass. It skips Tone and the filter, so a low, filtered bass stays clean underneath.");
        addKnob (split (r, 4), "crushBits", "Bits", red, Size::normal, "Fewer bits is rougher");
        addKnob (split (r, 3), "crushRate", "Rate", red, Size::normal, "Steps per cycle of the note, so the grit stays in key. Fewer is rougher.");
        addKnob (split (r, 2), "crushLow", "Low cut", red);
        addKnob (r, "crushHigh", "High cut", red);
    }
    {
        auto r = addCard ("Top end", next (3.6f), cyan);
        addKnob (split (r, 4), "topShelf", "Shelf", cyan, Size::normal, "A clean high shelf over the bass and Crush. It lifts what is there and adds no harmonics.");
        addKnob (split (r, 3), "topFrom", "From", cyan, Size::normal, "Where the shelf and the punch start");
        addKnob (split (r, 2), "topPunch", "Punch", cyan, Size::normal, "Raises the same range for a moment as each note starts");
        addKnob (r, "topLength", "Length", cyan, Size::normal, "How long the punch lasts");
    }

    // Row 4: noise and the kick
    y += cardH + gap;
    row (13.8f, 2);
    {
        auto r = addCard ("Noise", next (5.2f), grey);
        auto menus = r.removeFromLeft (r.getWidth() * 12 / 52).reduced (4, 0);
        addMenu (menus.withTrimmedTop (16).withHeight (24), "noiseType");
        addMenu (menus.withTrimmedTop (48).withHeight (24), "noiseMode", "Burst plays with each note. Bed runs while Live plays.");
        addKnob (split (r, 4), "noiseLevel", "Level", grey, Size::large);
        addKnob (split (r, 3), "noiseDec", "Decay", grey);
        addKnob (split (r, 2), "noiseHP", "Low cut", grey);
        addKnob (r, "noiseLP", "High cut", grey);
    }
    {
        auto r = addCard ("Kick duck", next (8.6f), green, "duckOn");
        addAndMakeVisible (duck);
        duck.setBounds (r.removeFromLeft (r.getWidth() * 24 / 86).reduced (6, 4));
        addKnob (split (r, 6), "duckDepth", "Depth", green, Size::large);
        addKnob (split (r, 5), "duckHold", "Hold", green);
        addKnob (split (r, 4), "duckRel", "Recovery", green);
        addKnob (split (r, 3), "duckHigh", "Highs", green, Size::normal, "Depth above the corner, including Crush");
        addKnob (split (r, 2), "duckXover", "Corner", green, Size::normal, "Depth works below this, Highs above it");
        addKnob (r, "noiseDuck", "Noise", green);
    }

    timerCallback();
    startTimerHz (15);
}

BasslayerPanel::~BasslayerPanel() { setLookAndFeel (nullptr); }

juce::Rectangle<int> BasslayerPanel::addCard (const juce::String& title, juce::Rectangle<int> bounds, juce::Colour colour, const char* switchId)
{
    cards.push_back ({ switchId == nullptr ? title : juce::String(), bounds, colour });

    if (switchId != nullptr)
    {
        addSwitch ({ bounds.getX() + 10, bounds.getY() + 4, 140, 20 }, switchId, title, colour);
        controls.back()->toggle->getProperties().set ("heading", true);
    }

    return bounds.reduced (6, 0).withTrimmedTop (25).withTrimmedBottom (4);
}

BasslayerPanel::Control& BasslayerPanel::addControl (const char* id)
{
    controls.push_back (std::make_unique<Control>());
    controls.back()->id = id;
    return *controls.back();
}

void BasslayerPanel::addKnob (juce::Rectangle<int> cell, const char* id, const char* name, juce::Colour colour, Size size, const char* tip)
{
    auto& c = addControl (id);
    auto* param = owner.state.getParameter (id);
    jassert (param != nullptr);
    const auto unit = param->getLabel();

    c.label.setText (name, juce::dontSendNotification);
    c.label.setJustificationType (juce::Justification::centred);
    c.label.setFont (juce::FontOptions (12.0f));
    c.label.setColour (juce::Label::textColourId, colours::quiet);
    c.label.setBorderSize ({ 0, 0, 0, 0 });
    c.label.setBounds (cell.removeFromTop (15));
    addAndMakeVisible (c.label);

    c.knob = std::make_unique<Knob>();
    c.knob->setLookAndFeel (&look); // before the text box is made, so it gets the right font and colours
    c.knob->getProperties().set ("small", size == Size::normal);
    c.knob->setSliderStyle (size == Size::bar ? juce::Slider::LinearVertical : juce::Slider::RotaryHorizontalVerticalDrag);
    c.knob->setTextBoxStyle (juce::Slider::TextBoxBelow, false, cell.getWidth(), 17);
    c.knob->setColour (juce::Slider::rotarySliderFillColourId, colour);
    c.knob->setTitle (param->getName (40));
    c.knob->setTooltip (tip);
    addAndMakeVisible (*c.knob);
    c.knobAttachment = std::make_unique<APVTS::SliderAttachment> (owner.state, id, *c.knob);
    c.knob->textFromValueFunction = [unit] (double v) { return tidy (v, unit); };
    c.knob->valueFromTextFunction = [] (const juce::String& t) { return untidy (t); };
    c.knob->updateText();

    c.knob->setBounds (cell);
}

void BasslayerPanel::addMenu (juce::Rectangle<int> bounds, const char* id, const char* tip)
{
    auto& c = addControl (id);
    auto* choice = dynamic_cast<juce::AudioParameterChoice*> (owner.state.getParameter (id));
    jassert (choice != nullptr);

    c.box = std::make_unique<juce::ComboBox>();
    c.box->addItemList (choice->choices, 1);
    c.box->setTitle (choice->getName (40));
    c.box->setTooltip (tip);
    c.box->setBounds (bounds);
    addAndMakeVisible (*c.box);
    c.boxAttachment = std::make_unique<APVTS::ComboBoxAttachment> (owner.state, id, *c.box);
}

void BasslayerPanel::addSwitch (juce::Rectangle<int> bounds, const char* id, const juce::String& text, juce::Colour colour, const char* tip)
{
    auto& c = addControl (id);
    c.toggle = std::make_unique<juce::ToggleButton> (text);
    c.toggle->setColour (juce::ToggleButton::tickColourId, colour);
    c.toggle->setTooltip (tip);
    c.toggle->setBounds (bounds);
    addAndMakeVisible (*c.toggle);
    c.toggleAttachment = std::make_unique<APVTS::ButtonAttachment> (owner.state, id, *c.toggle);
}

// False for anything that has no effect at the moment, so it can be dimmed
bool BasslayerPanel::isUseful (const juce::String& id) const
{
    const auto value = [this] (const char* name) { return owner.state.getRawParameterValue (name)->load(); };
    const auto on = [&] (const char* name) { return value (name) > 0.5f; };
    const auto timbre = on ("timbreOn");
    const auto any = [&id] (std::initializer_list<const char*> names) { for (auto* n : names) if (id == n) return true; return false; };

    if (any ({ "whoopMode", "whoopDir" }))  return ! on ("laneOn");
    if (id == "whoopThr")                   return ! on ("laneOn") && value ("whoopMode") > 1.5f;
    if (any ({ "slideTime", "ratGate", "ratFade" })) return on ("laneOn");
    if (any ({ "drive", "follow", "asym", "fold", "clean", "tone", "h2", "h3", "h4", "h5", "fmAmt", "crush", "noiseLevel", "filterMode", "toneSlope", "topShelf", "topPunch" })) return timbre;
    if (id == "topFrom")                    return timbre && (std::abs (value ("topShelf")) > 0.04f || value ("topPunch") > 0.0f);
    if (id == "topLength")                  return timbre && value ("topPunch") > 0.0f;
    if (id.startsWith ("fm"))               return timbre && value ("fmAmt") > 0.0f;
    if (id.startsWith ("crush"))            return timbre && value ("crush") > 0.0f;
    if (id == "noiseDec")                   return timbre && value ("noiseLevel") > 0.0f && ! on ("noiseMode");
    if (id == "noiseDuck")                  return timbre && on ("duckOn") && value ("noiseLevel") > 0.0f;
    if (id.startsWith ("noise"))            return timbre && value ("noiseLevel") > 0.0f;
    if (id == "filterCut")                  return timbre && on ("filterMode") && ! on ("filterTrack");
    if (id == "filterHarm")                 return timbre && on ("filterMode") && on ("filterTrack");
    if (id.startsWith ("filter"))           return timbre && on ("filterMode");
    if (any ({ "duckHigh", "duckXover" }))  return timbre && on ("duckOn");
    if (id.startsWith ("duck") && id != "duckOn") return on ("duckOn");
    if (id.startsWith ("lfo") && ! id.endsWith ("Target")) return on ((id.substring (0, 4) + "Target").toRawUTF8());
    return true;
}

void BasslayerPanel::timerCallback()
{
    const auto params = owner.readParams();

    for (auto& c : controls)
    {
        const auto useful = isUseful (c->id);

        // Dimmed controls still work, so a sound can be set up before it is switched on
        if (useful != c->useful)
        {
            c->useful = useful;
            const auto alpha = useful ? 1.0f : 0.38f;
            c->label.setAlpha (alpha);
            if (c->knob != nullptr)   c->knob->setAlpha (alpha);
            if (c->box != nullptr)    c->box->setAlpha (alpha);
            if (c->toggle != nullptr) c->toggle->setAlpha (alpha);
        }

        if (c->knob != nullptr)
            showMovement (*c, params);
    }

    presetButton.setButtonText (owner.getPresetName() + (owner.isPresetEdited() ? " *" : ""));

    if (keepSteps.getToggleState() != owner.getKeepSteps())
        keepSteps.setToggleState (owner.getKeepSteps(), juce::dontSendNotification);
}

void BasslayerPanel::showMovement (Control& c, const basslayer::Params& p)
{
    using Target = basslayer::LfoTarget;
    const auto& id = c.id;
    const auto target = id == "tone" ? Target::tone : id == "drive" ? Target::drive : id == "fold" ? Target::fold
                      : id == "filterCut" || id == "filterHarm" ? Target::cutoff : id == "filterRes" ? Target::resonance
                      : id == "crush" ? Target::crush : id == "noiseLevel" ? Target::noise
                      : id == "duckDepth" ? Target::duck : id == "whoopDepth" ? Target::whoop : Target::off;

    if (target == Target::off)
        return;

    double reach = 0.0;

    for (auto& lfo : p.lfos)
        if (c.useful && lfo.target == target)
            reach += std::abs (lfo.depth);

    const auto value = c.knob->getValue();
    const auto end = [&] (double amount)
    {
        if (id == "filterHarm")
            return value * std::exp2 (3.0 * amount);

        // The engine holds these four as 0 to 1, the knobs show 0 to 100%
        const bool percent = target == Target::resonance || target == Target::fold || target == Target::crush || target == Target::noise;
        return percent ? 100.0 * basslayer::modulated (target, value / 100.0, amount) : basslayer::modulated (target, value, amount);
    };

    c.knob->setMovement (reach > 0.0 ? end (-reach) : 0.0, reach > 0.0 ? end (reach) : 0.0);
}

//==============================================================================
void BasslayerPanel::showPresetMenu()
{
    constexpr int userBase = 1000, saveId = 1, deleteId = 2, folderId = 3, factoryBase = 100;
    const auto current = owner.getPresetName();
    const auto& factory = getFactoryPresets();
    const auto user = owner.getUserPresets();

    juce::PopupMenu menu;
    juce::String category;

    for (size_t i = 0; i < factory.size(); ++i)
    {
        if (category != factory[i].category)
        {
            category = factory[i].category;
            menu.addSectionHeader (category);
        }

        menu.addItem (factoryBase + (int) i, factory[i].name, true, current == factory[i].name);
    }

    menu.addColumnBreak();
    menu.addSectionHeader ("My presets");

    for (int i = 0; i < user.size(); ++i)
        menu.addItem (userBase + i, user[i].getFileNameWithoutExtension(), true, current == user[i].getFileNameWithoutExtension());

    if (user.isEmpty())
        menu.addItem (-1, "None saved yet", false);

    const auto currentFile = owner.getUserPresetFile (current);
    menu.addSeparator();
    menu.addItem (saveId, "Save as...");
    menu.addItem (deleteId, "Move \"" + current + "\" to the bin", currentFile.existsAsFile());
    menu.addItem (folderId, "Show my presets folder", owner.presetFolder.isDirectory());

    const juce::Component::SafePointer<BasslayerPanel> safe (this);
    menu.setLookAndFeel (&look);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presetButton).withParentComponent (this).withMinimumWidth (300),
                        [safe, user, currentFile] (int result)
    {
        if (safe == nullptr || result <= 0)
            return;

        auto& p = safe->owner;

        if (result >= userBase)                 p.loadUserPreset (user[result - userBase]);
        else if (result >= factoryBase)         p.loadFactoryPreset (result - factoryBase);
        else if (result == saveId)              safe->startSaving();
        else if (result == deleteId)            currentFile.moveToTrash();
        else if (result == folderId)            p.presetFolder.revealToUser();
    });
}

void BasslayerPanel::stepPreset (int direction)
{
    const auto& factory = getFactoryPresets();
    const auto user = owner.getUserPresets();
    const auto current = owner.getPresetName();
    const auto total = (int) factory.size() + user.size();
    int index = direction > 0 ? -1 : total;

    for (int i = 0; i < total; ++i)
        if (current == (i < (int) factory.size() ? juce::String (factory[(size_t) i].name) : user[i - (int) factory.size()].getFileNameWithoutExtension()))
            index = i;

    index = (index + direction + total) % total;

    if (index < (int) factory.size())
        owner.loadFactoryPreset (index);
    else
        owner.loadUserPreset (user[index - (int) factory.size()]);
}

void BasslayerPanel::startSaving()
{
    nameEditor.setText (owner.getPresetName(), false);
    nameEditor.setVisible (true);
    cancelButton.setVisible (true);
    presetButton.setVisible (false);
    nameEditor.grabKeyboardFocus();
    nameEditor.selectAll();
}

void BasslayerPanel::finishSaving (bool save)
{
    if (save)
    {
        auto name = nameEditor.getText().trim();

        // A factory name would show up twice in the menu, so the copy gets its own
        for (auto& f : getFactoryPresets())
            if (name.equalsIgnoreCase (f.name))
                name << " 2";

        if (! owner.saveUserPreset (name))
        {
            nameEditor.selectAll();
            return;
        }
    }

    nameEditor.setVisible (false);
    cancelButton.setVisible (false);
    presetButton.setVisible (true);
}

void BasslayerPanel::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);

    g.setColour (colours::orange);
    g.setFont (juce::FontOptions (23.0f, juce::Font::bold));
    g.drawText ("BASSLAYER", 16, 0, 220, 46, juce::Justification::centredLeft);

    g.setColour (colours::quiet);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("v" JucePlugin_VersionString, designWidth - 116, 0, 100, 46, juce::Justification::centredRight);

    for (auto& card : cards)
    {
        g.setColour (colours::card);
        g.fillRoundedRectangle (card.bounds.toFloat(), 7.0f);

        if (card.title.isNotEmpty())
        {
            g.setColour (card.colour);
            g.fillRoundedRectangle (juce::Rectangle<float> ((float) card.bounds.getX() + 10.0f, (float) card.bounds.getY() + 8.0f, 3.0f, 12.0f), 1.5f);
            g.setColour (colours::text);
            g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
            g.drawText (card.title, card.bounds.withHeight (28).withTrimmedLeft (19), juce::Justification::centredLeft);
        }
    }
}

//==============================================================================
BasslayerEditor::BasslayerEditor (BasslayerProcessor& p) : AudioProcessorEditor (p), owner (p), panel (p)
{
    constexpr auto w = BasslayerPanel::designWidth, h = BasslayerPanel::designHeight;
    const auto scale = juce::jlimit (0.7, 2.0, (double) owner.state.state.getProperty (scaleProperty, 1.0)); // read before anything resizes
    addAndMakeVisible (panel);

    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) w / h);
    setResizeLimits (w * 7 / 10, h * 7 / 10, w * 2, h * 2);

    setSize (juce::roundToInt (w * scale), juce::roundToInt (h * scale));
}

void BasslayerEditor::resized()
{
    const auto scale = (double) getWidth() / BasslayerPanel::designWidth;
    panel.setTransform (juce::AffineTransform::scale ((float) scale));
    owner.state.state.setProperty (scaleProperty, scale, nullptr);
}
