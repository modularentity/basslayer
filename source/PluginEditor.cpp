#include "PluginEditor.h"

namespace
{
constexpr int cellW = 84, rowH = 108, titleH = 22, headerH = 40, margin = 14, numColumns = 13, numRowsOfKnobs = 5;
constexpr int laneLabelW = 78, laneNumberH = 18, laneRowH = 26, laneH = titleH + laneNumberH + laneRowH * 4 + 14;

const juce::Colour background { 0xff17181b }, panel { 0xff212328 }, cellOff { 0xff2d3037 }, text { 0xffe6e6e6 },
                   accent { 0xffff8a3d }, movement { 0xff3fd7c0 }, whoopColour { 0xffd36bff }, slideColour { 0xffffd25a }, repeatColour { 0xffff7aa8 };

const char* const rowNames[] = { "Whoop", "Direction", "Slide", "Repeat" };
}

//==============================================================================
StepLane::StepLane (BasslayerProcessor& p) : owner (p)
{
    for (int row = 0; row < numRows; ++row)
    {
        for (int step = 0; step < basslayer::numSteps; ++step)
        {
            auto& cell = cells[(size_t) row][(size_t) step];
            cell.setTitle (juce::String (rowNames[row]) + ", step " + juce::String (step + 1));
            cell.onClick = [this, row, step] { advance (row, step); };
            addAndMakeVisible (cell);
        }
    }

    timerCallback();
    startTimerHz (30);
}

void StepLane::advance (int row, int step)
{
    auto s = owner.getStep (step);

    switch (row)
    {
        case whoop:     s.whoop = (s.whoop + 1) % 3; break;
        case direction: s.rise = ! s.rise; break;
        case slide:     s.slide = ! s.slide; break;
        case repeat:    s.repeat = s.repeat % 4 + 1; break;
        default:        break;
    }

    owner.setStep (step, s);
    refresh();
}

void StepLane::refresh()
{
    auto show = [] (juce::TextButton& b, const juce::String& label, juce::Colour colour, juce::Colour textColour)
    {
        b.setButtonText (label);
        b.setColour (juce::TextButton::buttonColourId, colour);
        b.setColour (juce::TextButton::textColourOffId, textColour);
    };

    const auto dark = juce::Colours::black.withAlpha (0.85f), faint = text.withAlpha (0.35f);

    for (int i = 0; i < basslayer::numSteps; ++i)
    {
        const auto s = owner.getStep (i);
        const auto n = (size_t) i;

        show (cells[whoop][n], s.whoop == 0 ? "-" : s.whoop == 1 ? "Half" : "Full",
              s.whoop == 0 ? cellOff : whoopColour.withAlpha (s.whoop == 1 ? 0.55f : 1.0f), s.whoop == 0 ? faint : dark);

        // Direction only matters on a step that whoops, so it is dimmed on the others.
        show (cells[direction][n], s.rise ? "Rise" : "Drop",
              s.whoop == 0 ? cellOff : whoopColour.withAlpha (0.35f), s.whoop == 0 ? faint : text);

        // A repeating step ignores slide.
        show (cells[slide][n], s.slide ? "On" : "-",
              s.slide ? slideColour.withAlpha (s.repeat > 1 ? 0.25f : 1.0f) : cellOff, s.slide ? dark : faint);

        show (cells[repeat][n], "x" + juce::String (s.repeat),
              s.repeat > 1 ? repeatColour : cellOff, s.repeat > 1 ? dark : faint);
    }
}

void StepLane::timerCallback()
{
    refresh(); // picks up steps recalled by the host. Unchanged buttons do not repaint.

    const auto step = owner.getPlayingStep();
    const auto active = owner.state.getRawParameterValue ("laneOn")->load() > 0.5f;

    if (active != shownActive)
    {
        shownActive = active;

        for (auto& row : cells)
            for (auto& cell : row)
                cell.setAlpha (active ? 1.0f : 0.45f);
    }

    if (step != shownStep)
    {
        shownStep = step;
        repaint();
    }
}

juce::Rectangle<int> StepLane::column (int step) const
{
    const auto w = getWidth() - laneLabelW;
    const auto x0 = laneLabelW + w * step / basslayer::numSteps, x1 = laneLabelW + w * (step + 1) / basslayer::numSteps;
    return { x0, 0, x1 - x0, getHeight() };
}

void StepLane::paint (juce::Graphics& g)
{
    g.setFont (juce::FontOptions (13.0f));
    g.setColour (text);

    for (int row = 0; row < numRows; ++row)
        g.drawText (rowNames[row], 0, laneNumberH + row * laneRowH, laneLabelW - 8, laneRowH, juce::Justification::centredLeft);

    for (int i = 0; i < basslayer::numSteps; ++i)
    {
        const auto number = column (i).withHeight (laneNumberH - 2).reduced (2, 0);

        if (i == shownStep)
        {
            g.setColour (accent);
            g.fillRoundedRectangle (number.toFloat(), 3.0f);
            g.setColour (juce::Colours::black);
        }
        else
        {
            g.setColour (text.withAlpha (i % 4 == 0 ? 0.95f : 0.45f)); // beats stand out
        }

        g.drawText (juce::String (i + 1), number, juce::Justification::centred);
    }
}

void StepLane::resized()
{
    for (int row = 0; row < numRows; ++row)
        for (int i = 0; i < basslayer::numSteps; ++i)
            cells[(size_t) row][(size_t) i].setBounds (column (i).withY (laneNumberH + row * laneRowH).withHeight (laneRowH).reduced (1));
}

//==============================================================================
void Knob::setMovement (double from, double to)
{
    if (std::abs (from - moveFrom) > 1.0e-6 || std::abs (to - moveTo) > 1.0e-6)
    {
        moveFrom = from;
        moveTo = to;
        repaint();
    }
}

void Knob::paint (juce::Graphics& g)
{
    juce::Slider::paint (g);

    if (moveTo - moveFrom < 1.0e-6)
        return;

    const auto layout = getLookAndFeel().getSliderLayout (*this);
    const auto area = layout.sliderBounds.toFloat();
    const auto radius = juce::jmin (area.getWidth(), area.getHeight()) / 2.0f - 1.5f;
    const auto angles = getRotaryParameters();
    auto angle = [&] (double value)
    {
        const auto p = (float) valueToProportionOfLength (juce::jlimit (getMinimum(), getMaximum(), value));
        return angles.startAngleRadians + p * (angles.endAngleRadians - angles.startAngleRadians);
    };

    juce::Path arc;
    arc.addCentredArc (area.getCentreX(), area.getCentreY(), radius, radius, 0.0f, angle (moveFrom), angle (moveTo), true);
    g.setColour (movement);
    g.strokePath (arc, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

//==============================================================================
BasslayerEditor::BasslayerEditor (BasslayerProcessor& p) : AudioProcessorEditor (p), owner (p), lane (p)
{
    addGroup ("Whoop", 0, 0, { "whoopMode", "whoopDir", "whoopDepth", "whoopTime", "whoopCurve", "whoopThr" });
    addGroup ("Envelope", 6, 0, { "attack", "decay", "sustain", "release" });
    addGroup ("Slide and ratchet", 10, 0, { "slideTime", "ratGate", "ratFade" });
    addGroup ("Timbre", 0, 1, { "timbreOn", "drive", "asym", "fold", "follow", "clean", "tone" });
    addGroup ("Noise", 7, 1, { "noiseType", "noiseMode", "noiseLevel", "noiseDec", "noiseHP", "noiseLP" });
    addGroup ("Filter", 0, 2, { "filterMode", "filterCut", "filterRes", "filterTrack", "filterHarm" });
    addGroup ("LFO 1", 5, 2, { "lfo1Target", "lfo1Shape", "lfo1Rate", "lfo1Depth" });
    addGroup ("LFO 2", 9, 2, { "lfo2Target", "lfo2Shape", "lfo2Rate", "lfo2Depth" });
    addGroup ("Harmonics", 0, 3, { "h2", "h3", "h4", "h5" });
    addGroup ("FM", 4, 3, { "fmAmt", "fmRatio", "fmDecay", "fmSus" });
    addGroup ("Sizzle", 8, 3, { "sizzle", "sizzleFreq", "sizzleDec", "sizzleSweep" });
    addGroup ("Kick duck", 0, 4, { "duckOn", "duckDepth", "duckHold", "duckRel", "duckHigh", "duckXover", "noiseDuck" });
    addGroup ("Pitch and level", 7, 4, { "tune", "velLevel", "output" });

    laneOn.setColour (juce::ToggleButton::tickColourId, accent);
    addAndMakeVisible (laneOn);
    laneOnAttachment = std::make_unique<APVTS::ButtonAttachment> (owner.state, "laneOn", laneOn);
    addAndMakeVisible (lane);

    setSize (margin * 2 + cellW * numColumns, headerH + laneH + 6 + rowH * numRowsOfKnobs + margin / 2);
    timerCallback();
    startTimerHz (10);
}

void BasslayerEditor::addGroup (const juce::String& title, int column, int row, std::initializer_list<const char*> ids)
{
    Group group { title,
                  { margin + column * cellW, headerH + laneH + 6 + row * rowH, (int) ids.size() * cellW, rowH - 5 },
                  {} };

    for (auto* id : ids)
    {
        auto c = std::make_unique<Control>();
        auto* param = owner.state.getParameter (id);

        c->id = id;
        c->needsTimbre = (param->getVersionHint() == 3 && c->id != "timbreOn") || c->id.startsWith ("filter");
        c->staysUsable = c->needsTimbre || c->id.startsWith ("lfo"); // so a sound can be set up before switching it on
        c->label.setText (param->getName (32), juce::dontSendNotification);
        c->label.setJustificationType (juce::Justification::centred);
        c->label.setFont (juce::FontOptions (12.0f));
        c->label.setColour (juce::Label::textColourId, text);
        addAndMakeVisible (c->label);

        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (param))
        {
            c->box = std::make_unique<juce::ComboBox>();
            c->box->addItemList (choice->choices, 1);
            c->box->setTitle (param->getName (32));
            addAndMakeVisible (*c->box);
            c->boxAttachment = std::make_unique<APVTS::ComboBoxAttachment> (owner.state, id, *c->box);
        }
        else if (dynamic_cast<juce::AudioParameterBool*> (param) != nullptr)
        {
            c->toggle = std::make_unique<juce::ToggleButton>();
            c->toggle->setTitle (param->getName (32));
            c->toggle->setColour (juce::ToggleButton::tickColourId, accent);
            addAndMakeVisible (*c->toggle);
            c->toggleAttachment = std::make_unique<APVTS::ButtonAttachment> (owner.state, id, *c->toggle);
        }
        else
        {
            c->slider = std::make_unique<Knob>();
            c->slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 78, 17);
            c->slider->setColour (juce::Slider::rotarySliderFillColourId, accent);
            c->slider->setColour (juce::Slider::thumbColourId, accent);
            c->slider->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            c->slider->setTitle (param->getName (32));
            addAndMakeVisible (*c->slider);
            c->sliderAttachment = std::make_unique<APVTS::SliderAttachment> (owner.state, id, *c->slider);

            if (param->getLabel().isNotEmpty())
                c->slider->setTextValueSuffix (" " + param->getLabel());
        }

        group.controls.push_back (std::move (c));
    }

    groups.push_back (std::move (group));
}

void BasslayerEditor::timerCallback()
{
    // Dim whatever has no effect at the moment.
    auto on = [this] (const char* id) { return owner.state.getRawParameterValue (id)->load() > 0.5f; };
    const auto laneActive = on ("laneOn"), timbreActive = on ("timbreOn"), bed = on ("noiseMode");

    for (auto& group : groups)
    {
        for (auto& c : group.controls)
        {
            auto useful = true;

            if (c->id == "whoopMode" || c->id == "whoopDir" || c->id == "whoopThr")
                useful = ! laneActive; // the lane decides which notes whoop, and which way
            else if (c->needsTimbre)
                useful = timbreActive && ! (bed && c->id == "noiseDec");

            if (c->id.startsWith ("filter") && c->id != "filterMode")
                useful = timbreActive && on ("filterMode")
                         && ! (c->id == "filterCut" && on ("filterTrack")) && ! (c->id == "filterHarm" && ! on ("filterTrack"));
            else if (c->id.startsWith ("lfo") && ! c->id.endsWith ("Target"))
                useful = on ((c->id.substring (0, 4) + "Target").toRawUTF8());

            if (useful == c->useful)
                continue;

            c->useful = useful;

            for (auto* child : { (juce::Component*) c->slider.get(), (juce::Component*) c->box.get(), (juce::Component*) &c->label })
            {
                if (child != nullptr)
                {
                    child->setEnabled (useful || c->staysUsable);
                    child->setAlpha (useful ? 1.0f : 0.4f);
                }
            }
        }
    }

    showMovement();
}

void BasslayerEditor::showMovement()
{
    using Target = basslayer::LfoTarget;
    const auto p = owner.readParams();

    for (auto& group : groups)
    {
        for (auto& c : group.controls)
        {
            if (c->slider == nullptr)
                continue;

            const auto target = c->id == "tone" ? Target::tone : c->id == "drive" ? Target::drive : c->id == "fold" ? Target::fold
                              : c->id == "filterCut" || c->id == "filterHarm" ? Target::cutoff : c->id == "filterRes" ? Target::resonance
                              : c->id == "sizzle" ? Target::sizzle : c->id == "noiseLevel" ? Target::noise
                              : c->id == "duckDepth" ? Target::duck : c->id == "whoopDepth" ? Target::whoop : Target::off;
            double reach = 0.0;

            for (auto& lfo : p.lfos)
                if (c->useful && target != Target::off && lfo.target == target)
                    reach += std::abs (lfo.depth);

            const auto value = c->slider->getValue();
            auto end = [&] (double amount)
            {
                if (c->id == "filterHarm")
                    return value * std::exp2 (3.0 * amount);

                // The engine holds these four as 0 to 1, the knobs show 0 to 100%
                const bool percent = target == Target::resonance || target == Target::fold || target == Target::sizzle || target == Target::noise;
                return percent ? 100.0 * basslayer::modulated (target, value / 100.0, amount) : basslayer::modulated (target, value, amount);
            };

            c->slider->setMovement (reach > 0.0 ? end (-reach) : 0.0, reach > 0.0 ? end (reach) : 0.0);
        }
    }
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

    g.setColour (panel);
    g.fillRoundedRectangle (juce::Rectangle<int> (margin / 2, headerH, getWidth() - margin, laneH).toFloat(), 6.0f);

    for (auto& group : groups)
    {
        g.setColour (panel);
        g.fillRoundedRectangle (group.bounds.reduced (2, 0).toFloat(), 6.0f);
        g.setColour (text.withAlpha (0.75f));
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (group.title, group.bounds.withHeight (titleH + 4).withTrimmedLeft (8), juce::Justification::centredLeft);
    }
}

void BasslayerEditor::resized()
{
    laneOn.setBounds (margin - 2, headerH + 2, 160, titleH);
    lane.setBounds (margin + 4, headerH + titleH + 4, getWidth() - margin * 2 - 6, laneNumberH + laneRowH * 4);

    for (auto& group : groups)
    {
        auto area = group.bounds.withTrimmedTop (titleH);

        for (auto& c : group.controls)
        {
            auto cell = area.removeFromLeft (cellW).withTrimmedBottom (4);
            c->label.setBounds (cell.removeFromTop (17));

            if (c->slider != nullptr)  c->slider->setBounds (cell);
            if (c->box != nullptr)     c->box->setBounds (cell.withSizeKeepingCentre (cellW - 6, 24));
            if (c->toggle != nullptr)  c->toggle->setBounds (cell.withSizeKeepingCentre (28, 28));
        }
    }
}
