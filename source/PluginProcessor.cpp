#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
juce::NormalisableRange<float> logRange (float lo, float hi)
{
    return { lo, hi,
             [] (float a, float b, float n) { return a * std::pow (b / a, n); },
             [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); },
             [] (float a, float b, float v) { return juce::jlimit (a, b, v); } };
}

// Bits: 0-1 whoop, 2 rise, 3 slide, 4-5 repeat minus 1
juce::uint8 pack (const basslayer::Step& s)
{
    return (juce::uint8) (juce::jlimit (0, 2, s.whoop) | (s.rise ? 4 : 0) | (s.slide ? 8 : 0)
                          | ((juce::jlimit (1, 4, s.repeat) - 1) << 4));
}

basslayer::Step unpack (juce::uint8 b)
{
    return { juce::jmin (2, b & 3), (b & 4) != 0, (b & 8) != 0, ((b >> 4) & 3) + 1 };
}

const juce::Identifier stepsProperty { "steps" };

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    // Parameter IDs are saved inside Live sets. Never rename or reuse one.
    // The second number is the version a parameter first appeared in.
    int since = 1;
    auto add = [&layout, &since] (const char* id, const char* name, juce::NormalisableRange<float> range,
                          float def, const char* unit, int decimals)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, since }, name, range, def,
            juce::AudioParameterFloatAttributes()
                .withLabel (unit)
                .withStringFromValueFunction ([decimals] (float v, int) { return juce::String (v, decimals); })));
    };

    add ("tune", "Tune", { -100.0f, 100.0f, 0.1f }, 0.0f, "cents", 1);

    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "whoopMode", 1 }, "Whoop On",
                                                              juce::StringArray { "Off", "Every note", "Velocity" }, 2));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "whoopDir", 1 }, "Whoop Direction",
                                                              juce::StringArray { "Drop", "Rise" }, 0));
    add ("whoopDepth", "Whoop Depth", { 0.0f, 24.0f, 0.1f }, 12.0f, "st", 1);
    add ("whoopTime", "Whoop Time", logRange (30.0f, 500.0f), 150.0f, "ms", 0);
    add ("whoopCurve", "Whoop Curve", { 0.5f, 5.0f, 0.01f }, 2.2f, "", 2);
    add ("whoopThr", "Whoop Velocity", { 1.0f, 127.0f, 1.0f }, 105.0f, "", 0);

    add ("attack", "Attack", logRange (0.5f, 60.0f), 3.0f, "ms", 1);
    add ("decay", "Decay", logRange (20.0f, 800.0f), 150.0f, "ms", 0);
    add ("sustain", "Sustain", { 0.0f, 100.0f, 0.1f }, 20.0f, "%", 0);
    add ("release", "Release", logRange (5.0f, 400.0f), 60.0f, "ms", 0);

    add ("velLevel", "Velocity to Level", { 0.0f, 24.0f, 0.1f }, 9.0f, "dB", 1);
    add ("output", "Output", { -36.0f, 0.0f, 0.1f }, -6.0f, "dB", 1);

    since = 2;
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "laneOn", since }, "Step Lane On", false));
    add ("slideTime", "Slide Time", logRange (10.0f, 400.0f), 70.0f, "ms", 0);
    add ("ratGate", "Ratchet Length", { 10.0f, 100.0f, 0.1f }, 75.0f, "%", 0);
    add ("ratFade", "Ratchet Fade", { 0.0f, 100.0f, 0.1f }, 25.0f, "%", 0);

    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "duckOn", since }, "Duck On", false));
    add ("duckDepth", "Duck Depth", { 0.0f, 36.0f, 0.1f }, 18.0f, "dB", 1);
    add ("duckHold", "Duck Hold", { 0.0f, 150.0f, 0.1f }, 30.0f, "ms", 0);
    add ("duckRel", "Duck Recovery", logRange (30.0f, 400.0f), 170.0f, "ms", 0);

    return layout;
}
} // namespace

BasslayerProcessor::BasslayerProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "Basslayer", createLayout())
{
    auto get = [this] (const char* id) { auto* p = state.getRawParameterValue (id); jassert (p != nullptr); return p; };

    tune = get ("tune");
    whoopMode = get ("whoopMode");   whoopDir = get ("whoopDir");     whoopDepth = get ("whoopDepth");
    whoopTime = get ("whoopTime");   whoopCurve = get ("whoopCurve"); whoopThr = get ("whoopThr");
    attack = get ("attack");         decay = get ("decay");
    sustain = get ("sustain");       release = get ("release");
    velLevel = get ("velLevel");     output = get ("output");
    laneOn = get ("laneOn");         slideTime = get ("slideTime");
    ratGate = get ("ratGate");       ratFade = get ("ratFade");
    duckOn = get ("duckOn");         duckDepth = get ("duckDepth");
    duckHold = get ("duckHold");     duckRel = get ("duckRel");
}

void BasslayerProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
    outputGain.reset (sampleRate, 0.02);
    outputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
}

bool BasslayerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

basslayer::Params BasslayerProcessor::readParams() const
{
    basslayer::Params p;
    p.tuneCents = tune->load();
    p.whoopMode = static_cast<basslayer::WhoopMode> (juce::roundToInt (whoopMode->load()));
    p.whoopRise = whoopDir->load() > 0.5f;
    p.whoopDepth = whoopDepth->load();
    p.whoopTimeMs = whoopTime->load();
    p.whoopCurve = whoopCurve->load();
    p.whoopThreshold = whoopThr->load();
    p.attackMs = attack->load();
    p.decayMs = decay->load();
    p.sustain = sustain->load() / 100.0f;
    p.releaseMs = release->load();
    p.velToLevelDb = velLevel->load();
    p.laneOn = laneOn->load() > 0.5f;
    p.slideMs = slideTime->load();
    p.ratchetGate = ratGate->load() / 100.0f;
    p.ratchetFade = ratFade->load() / 100.0f;
    p.duckOn = duckOn->load() > 0.5f;
    p.duckDepthDb = duckDepth->load();
    p.duckHoldMs = duckHold->load();
    p.duckRecoveryMs = duckRel->load();
    return p;
}

basslayer::Step BasslayerProcessor::getStep (int index) const { return unpack (steps[(size_t) index].load()); }

void BasslayerProcessor::setStep (int index, const basslayer::Step& step)
{
    steps[(size_t) index].store (pack (step));
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); // so Live knows the set has changed
}

basslayer::Lane BasslayerProcessor::readLane() const
{
    basslayer::Lane lane;

    for (size_t i = 0; i < lane.size(); ++i)
        lane[i] = unpack (steps[i].load());

    return lane;
}

basslayer::Transport BasslayerProcessor::readTransport() const
{
    basslayer::Transport t;

    if (auto* host = getPlayHead())
    {
        if (const auto position = host->getPosition())
        {
            if (const auto bpm = position->getBpm(); bpm.hasValue() && *bpm > 1.0)
                t.bpm = *bpm;

            if (const auto quarters = position->getPpqPosition())
            {
                t.playing = position->getIsPlaying();
                t.quarters = *quarters - position->getPpqPositionOfLastBarStart().orFallback (0.0);
            }
        }
    }

    return t;
}

void BasslayerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    const auto params = readParams(); // sound settings are taken when a note starts
    outputGain.setTargetValue (juce::Decibels::decibelsToGain (output->load()));

    auto* left = buffer.getWritePointer (0);
    const auto numSamples = buffer.getNumSamples();
    int pos = 0;

    const auto lane = readLane();
    const auto start = readTransport();
    const auto quartersPerSample = start.bpm / (60.0 * getSampleRate());

    auto transportAt = [&] (int sample)
    {
        auto t = start;
        t.quarters += sample * quartersPerSample;
        return t;
    };

    playingStep.store (start.playing ? (int) ((juce::int64) std::floor (start.quarters * 4.0) & 15) : -1);

    auto render = [&] (int end)
    {
        for (; pos < end; ++pos)
            left[pos] = engine.next (params, transportAt (pos)) * outputGain.getNextValue();
    };

    for (const auto meta : midi) // split at each note, so timing is sample-accurate
    {
        render (juce::jlimit (pos, numSamples, meta.samplePosition));

        const auto m = meta.getMessage();
        const auto now = transportAt (meta.samplePosition);

        if (m.isNoteOn())             engine.noteOn (params, lane, now, m.getNoteNumber(), m.getVelocity());
        else if (m.isNoteOff())       engine.noteOff (params, lane, now, m.getNoteNumber());
        else if (m.isAllNotesOff())   engine.allNotesOff();
        else if (m.isAllSoundOff())   engine.reset();
    }

    render (numSamples);
    midi.clear();

    for (int ch = 1; ch < buffer.getNumChannels(); ++ch)
        buffer.copyFrom (ch, 0, buffer, 0, 0, numSamples);
}

void BasslayerProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::StringArray values;

    for (auto& step : steps)
        values.add (juce::String ((int) step.load()));

    auto tree = state.copyState();
    tree.setProperty (stepsProperty, values.joinIntoString (" "), nullptr);

    if (auto xml = tree.createXml())
        copyXmlToBinary (*xml, dest);
}

void BasslayerProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        if (! xml->hasTagName (state.state.getType()))
            return;

        // Sets saved with version 0.1 have no steps, which leaves the lane blank.
        const auto values = juce::StringArray::fromTokens (xml->getStringAttribute (stepsProperty), false);

        for (int i = 0; i < basslayer::numSteps; ++i)
            steps[(size_t) i].store (pack (unpack ((juce::uint8) (values[i].getIntValue() & 63))));

        state.replaceState (juce::ValueTree::fromXml (*xml));
    }
}

juce::AudioProcessorEditor* BasslayerProcessor::createEditor() { return new BasslayerEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BasslayerProcessor(); }
