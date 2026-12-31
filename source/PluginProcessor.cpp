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

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    // Parameter IDs are saved inside Live sets. Never rename or reuse one.
    auto add = [&layout] (const char* id, const char* name, juce::NormalisableRange<float> range,
                          float def, const char* unit, int decimals)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name, range, def,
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
    return p;
}

void BasslayerProcessor::handleMidi (const juce::MidiMessage& m, const basslayer::Params& p)
{
    if (m.isNoteOn())                                engine.noteOn (p, m.getNoteNumber(), m.getVelocity());
    else if (m.isNoteOff())                          engine.noteOff (m.getNoteNumber());
    else if (m.isAllNotesOff())                      engine.allNotesOff();
    else if (m.isAllSoundOff())                      engine.reset();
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

    auto render = [&] (int end)
    {
        for (; pos < end; ++pos)
            left[pos] = engine.next() * outputGain.getNextValue();
    };

    for (const auto meta : midi) // split at each note, so timing is sample-accurate
    {
        render (juce::jlimit (pos, numSamples, meta.samplePosition));
        handleMidi (meta.getMessage(), params);
    }

    render (numSamples);
    midi.clear();

    for (int ch = 1; ch < buffer.getNumChannels(); ++ch)
        buffer.copyFrom (ch, 0, buffer, 0, 0, numSamples);
}

void BasslayerProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = state.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void BasslayerProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (state.state.getType()))
            state.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* BasslayerProcessor::createEditor() { return new BasslayerEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BasslayerProcessor(); }
