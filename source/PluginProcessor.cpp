#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Presets.h"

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

const juce::Identifier stepsProperty { "steps" }, presetProperty { "preset" }, editedProperty { "presetEdited" },
                       keepStepsProperty { "keepSteps" };
const char* const presetExtension = ".basslayer";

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

    since = 3;
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "timbreOn", since }, "Timbre On", false));
    add ("drive", "Drive", { 0.0f, 36.0f, 0.1f }, 12.0f, "dB", 1);
    add ("asym", "Asymmetry", { 0.0f, 100.0f, 0.1f }, 20.0f, "%", 0);
    add ("fold", "Fold", { 0.0f, 100.0f, 0.1f }, 0.0f, "%", 0);
    add ("follow", "Drive Follow", { 0.0f, 100.0f, 0.1f }, 60.0f, "%", 0);
    add ("clean", "Clean Sine", { 0.0f, 100.0f, 0.1f }, 35.0f, "%", 0);
    add ("tone", "Tone", logRange (150.0f, 12000.0f), 1800.0f, "Hz", 0);

    add ("h2", "2nd Harmonic", { 0.0f, 100.0f, 0.1f }, 0.0f, "%", 0);
    add ("h3", "3rd Harmonic", { 0.0f, 100.0f, 0.1f }, 0.0f, "%", 0);
    add ("h4", "4th Harmonic", { 0.0f, 100.0f, 0.1f }, 0.0f, "%", 0);
    add ("h5", "5th Harmonic", { 0.0f, 100.0f, 0.1f }, 0.0f, "%", 0);

    add ("fmAmt", "FM Amount", { 0.0f, 100.0f, 0.1f }, 0.0f, "%", 0);
    add ("fmRatio", "FM Ratio", { 1.0f, 8.0f, 1.0f }, 2.0f, "x", 0);
    add ("fmDecay", "FM Decay", logRange (10.0f, 800.0f), 90.0f, "ms", 0);
    add ("fmSus", "FM Sustain", { 0.0f, 100.0f, 0.1f }, 25.0f, "%", 0);

    // Sizzle lived here until 0.5. Its IDs (sizzle, sizzleFreq, sizzleDec, sizzleSweep) must not be used again.

    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "noiseType", since }, "Noise Type",
                                                              juce::StringArray { "White", "Pink", "Blue", "Crackle", "Digital" }, 3));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "noiseMode", since }, "Noise Mode",
                                                              juce::StringArray { "Burst", "Bed" }, 0));
    add ("noiseLevel", "Noise Level", { 0.0f, 100.0f, 0.1f }, 0.0f, "%", 0);
    add ("noiseDec", "Noise Decay", logRange (8.0f, 600.0f), 60.0f, "ms", 0);
    add ("noiseHP", "Noise Low Cut", logRange (200.0f, 12000.0f), 2500.0f, "Hz", 0);
    add ("noiseLP", "Noise High Cut", logRange (1000.0f, 16000.0f), 12000.0f, "Hz", 0);

    add ("duckHigh", "Duck Highs", { 0.0f, 24.0f, 0.1f }, 4.0f, "dB", 1);
    add ("duckXover", "Duck Corner", logRange (60.0f, 500.0f), 160.0f, "Hz", 0);
    add ("noiseDuck", "Duck Noise", { 0.0f, 36.0f, 0.1f }, 12.0f, "dB", 1);

    since = 4;
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "filterMode", since }, "Filter Mode",
                                                              juce::StringArray { "Off", "Low", "Band", "Notch" }, 0));
    add ("filterCut", "Cutoff", logRange (40.0f, 12000.0f), 12000.0f, "Hz", 0);
    add ("filterRes", "Resonance", { 0.0f, 100.0f, 0.1f }, 0.0f, "%", 0);
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "filterTrack", since }, "Key Track", false));
    add ("filterHarm", "Track Harmonic", { 1.0f, 16.0f, 1.0f }, 6.0f, "x", 0);

    // All ten rates and targets are here from the start: adding one later would shift existing automation.
    for (int i = 1; i <= 2; ++i)
    {
        const auto id = "lfo" + juce::String (i), name = "LFO " + juce::String (i) + " ";

        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id + "Target", since }, name + "Target",
            juce::StringArray { "Off", "Tone", "Cutoff", "Resonance", "Drive", "Fold", "Crush", "Noise", "Duck", "Whoop" }, 0));
        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id + "Shape", since }, name + "Shape",
            juce::StringArray { "Sine", "Triangle", "Saw", "Square", "Random" }, 0));
        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id + "Rate", since }, name + "Rate",
            juce::StringArray { "1/16", "1/8T", "1/8", "3/16", "1/4", "3/8", "1/2", "1 bar", "2 bars", "4 bars" }, 6));
        add ((id + "Depth").toRawUTF8(), (name + "Depth").toRawUTF8(), { -100.0f, 100.0f, 0.1f }, 50.0f, "%", 0);
    }

    since = 5;
    add ("crush", "Crush Level", { 0.0f, 100.0f, 0.1f }, 0.0f, "%", 0);
    add ("crushBits", "Crush Bits", { 1.0f, 8.0f, 0.1f }, 3.0f, "bits", 1);
    add ("crushRate", "Crush Rate", { 4.0f, 64.0f, 1.0f, 0.5f }, 16.0f, "x", 0);
    add ("crushLow", "Crush Low Cut", logRange (60.0f, 4000.0f), 400.0f, "Hz", 0);
    add ("crushHigh", "Crush High Cut", logRange (1000.0f, 16000.0f), 6000.0f, "Hz", 0);

    since = 6;
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "toneSlope", since }, "Tone Slope",
                                                              juce::StringArray { "24 dB", "12 dB" }, 0));
    // Bright was here in 0.5.1 only. Its IDs (bright, brightFrom) must not be used again.

    since = 7;
    add ("topShelf", "Top Shelf", { -12.0f, 12.0f, 0.1f }, 0.0f, "dB", 1);
    add ("topFrom", "Top From", logRange (300.0f, 10000.0f), 2000.0f, "Hz", 0);
    add ("topPunch", "Top Punch", { 0.0f, 12.0f, 0.1f }, 0.0f, "dB", 1);
    add ("topLength", "Top Punch Length", logRange (10.0f, 300.0f), 60.0f, "ms", 0);

    since = 8;
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "wave", since }, "Wave",
                                                              juce::StringArray { "Sine", "Sharktooth", "Saw" }, 0));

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

    timbreOn = get ("timbreOn");     drive = get ("drive");           asym = get ("asym");
    fold = get ("fold");             follow = get ("follow");         clean = get ("clean");
    tone = get ("tone");             h2 = get ("h2");                 h3 = get ("h3");
    h4 = get ("h4");                 h5 = get ("h5");
    fmAmt = get ("fmAmt");           fmRatio = get ("fmRatio");
    fmDecay = get ("fmDecay");       fmSus = get ("fmSus");
    crush = get ("crush");           crushBits = get ("crushBits");   crushRate = get ("crushRate");
    crushLow = get ("crushLow");     crushHigh = get ("crushHigh");
    toneSlope = get ("toneSlope");
    wave = get ("wave");
    topShelf = get ("topShelf");     topFrom = get ("topFrom");
    topPunch = get ("topPunch");     topLength = get ("topLength");
    noiseLevel = get ("noiseLevel"); noiseType = get ("noiseType");   noiseMode = get ("noiseMode");
    noiseDec = get ("noiseDec");     noiseHP = get ("noiseHP");       noiseLP = get ("noiseLP");
    noiseDuck = get ("noiseDuck");   duckHigh = get ("duckHigh");     duckXover = get ("duckXover");

    filterMode = get ("filterMode"); filterCut = get ("filterCut");   filterRes = get ("filterRes");
    filterTrack = get ("filterTrack"); filterHarm = get ("filterHarm");

    for (size_t i = 0; i < lfos.size(); ++i)
    {
        const auto id = "lfo" + juce::String ((int) i + 1);
        lfos[i] = { get ((id + "Target").toRawUTF8()), get ((id + "Shape").toRawUTF8()),
                    get ((id + "Rate").toRawUTF8()), get ((id + "Depth").toRawUTF8()) };
    }

    state.state.setProperty (presetProperty, "Plain Sine", nullptr);
    rememberPreset();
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

    p.wave = static_cast<basslayer::Wave> (juce::roundToInt (wave->load()));

    auto& t = p.timbre;
    t.on = timbreOn->load() > 0.5f;
    t.driveDb = drive->load();
    t.asymmetry = asym->load() / 100.0f;
    t.fold = fold->load() / 100.0f;
    t.follow = follow->load() / 100.0f;
    t.clean = clean->load() / 100.0f;
    t.toneHz = tone->load();
    t.harmonics = { h2->load() / 100.0f, h3->load() / 100.0f, h4->load() / 100.0f, h5->load() / 100.0f };
    t.fmAmount = fmAmt->load() / 100.0f;
    t.fmRatio = juce::roundToInt (fmRatio->load());
    t.fmDecayMs = fmDecay->load();
    t.fmSustain = fmSus->load() / 100.0f;
    t.crush = crush->load() / 100.0f;
    t.crushBits = crushBits->load();
    t.crushRate = juce::roundToInt (crushRate->load());
    t.crushLowHz = crushLow->load();
    t.crushHighHz = crushHigh->load();
    t.gentleTone = toneSlope->load() > 0.5f;
    t.topShelfDb = topShelf->load();
    t.topHz = topFrom->load();
    t.topPunchDb = topPunch->load();
    t.topPunchMs = topLength->load();
    t.noise = noiseLevel->load() / 100.0f;
    t.noiseType = static_cast<basslayer::NoiseType> (juce::roundToInt (noiseType->load()));
    t.noiseBed = noiseMode->load() > 0.5f;
    t.noiseDecayMs = noiseDec->load();
    t.noiseHpHz = noiseHP->load();
    t.noiseLpHz = noiseLP->load();
    t.noiseDuckDb = noiseDuck->load();
    t.duckHighDb = duckHigh->load();
    t.duckCornerHz = duckXover->load();
    t.filterMode = static_cast<basslayer::FilterMode> (juce::roundToInt (filterMode->load()));
    t.cutoffHz = filterCut->load();
    t.resonance = filterRes->load() / 100.0f;
    t.keyTrack = filterTrack->load() > 0.5f;
    t.trackHarmonic = filterHarm->load();

    for (size_t i = 0; i < lfos.size(); ++i)
        p.lfos[i] = { static_cast<basslayer::LfoTarget> (juce::roundToInt (lfos[i].target->load())),
                      static_cast<basslayer::LfoShape> (juce::roundToInt (lfos[i].shape->load())),
                      juce::roundToInt (lfos[i].rate->load()), lfos[i].depth->load() / 100.0f };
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
                t.songQuarters = *quarters;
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
        t.songQuarters += sample * quartersPerSample;
        return t;
    };

    lastBpm.store ((float) start.bpm);
    beatPosition.store (start.playing ? (float) (start.quarters - std::floor (start.quarters)) : -1.0f);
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

        if (m.isNoteOn())             lastNote.store (m.getNoteNumber());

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
    auto tree = state.copyState();
    tree.setProperty (editedProperty, isPresetEdited(), nullptr);
    tree.setProperty (stepsProperty, packedSteps(), nullptr);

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
        editedWhenLoaded = state.state.getProperty (editedProperty, false);
        rememberPreset();
    }
}

//==============================================================================
// Presets. Everything here runs on the message thread.

juce::String BasslayerProcessor::packedSteps() const
{
    juce::StringArray values;

    for (auto& step : steps)
        values.add (juce::String ((int) step.load()));

    return values.joinIntoString (" ");
}

void BasslayerProcessor::applyPreset (const juce::String& name, const std::map<juce::String, float>& values, const basslayer::Lane& lane)
{
    for (auto* parameter : getParameters())
    {
        auto* p = dynamic_cast<juce::RangedAudioParameter*> (parameter);

        if (p == nullptr || p->paramID == "tune") // tuning belongs to the track, so presets leave it alone
            continue;

        const auto found = values.find (p->paramID);
        const auto target = found != values.end() ? p->convertTo0to1 (found->second) : p->getDefaultValue();

        if (std::abs (p->getValue() - target) > 1.0e-7f)
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (target);
            p->endChangeGesture();
        }
    }

    if (! getKeepSteps())
        for (int i = 0; i < basslayer::numSteps; ++i)
            steps[(size_t) i].store (pack (lane[(size_t) i]));

    state.state.setProperty (presetProperty, name, nullptr);
    editedWhenLoaded = false;
    rememberPreset();
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

void BasslayerProcessor::loadFactoryPreset (int index)
{
    const auto& preset = getFactoryPresets()[(size_t) index];
    std::map<juce::String, float> values;

    for (auto& pair : juce::StringArray::fromTokens (preset.values, ";", ""))
        if (pair.isNotEmpty())
            values[pair.upToFirstOccurrenceOf ("=", false, false)] = pair.fromFirstOccurrenceOf ("=", false, false).getFloatValue();

    applyPreset (preset.name, values, parseSteps (preset.steps));
}

bool BasslayerProcessor::loadUserPreset (const juce::File& file)
{
    const auto xml = juce::parseXML (file);

    if (xml == nullptr || ! xml->hasTagName ("BasslayerPreset"))
        return false;

    std::map<juce::String, float> values;

    for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
        values[e->getStringAttribute ("id")] = (float) e->getDoubleAttribute ("value");

    const auto packed = juce::StringArray::fromTokens (xml->getStringAttribute ("steps"), false);
    basslayer::Lane lane {};

    for (int i = 0; i < basslayer::numSteps; ++i)
        lane[(size_t) i] = unpack ((juce::uint8) (packed[i].getIntValue() & 63));

    applyPreset (file.getFileNameWithoutExtension(), values, lane);
    return true;
}

bool BasslayerProcessor::saveUserPreset (const juce::String& name)
{
    const auto file = getUserPresetFile (name);

    if (file == juce::File() || ! presetFolder.createDirectory())
        return false;

    juce::XmlElement xml ("BasslayerPreset");
    xml.setAttribute ("version", JucePlugin_VersionString);
    xml.setAttribute ("steps", packedSteps());

    for (auto* parameter : getParameters())
    {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (parameter); p != nullptr && p->paramID != "tune")
        {
            auto* e = xml.createNewChildElement ("PARAM");
            e->setAttribute ("id", p->paramID);
            e->setAttribute ("value", p->convertFrom0to1 (p->getValue()));
        }
    }

    if (! xml.writeTo (file))
        return false;

    state.state.setProperty (presetProperty, file.getFileNameWithoutExtension(), nullptr);
    editedWhenLoaded = false;
    rememberPreset();
    return true;
}

juce::File BasslayerProcessor::getUserPresetFile (const juce::String& name) const
{
    const auto legal = juce::File::createLegalFileName (name.trim());
    return legal.isEmpty() ? juce::File() : presetFolder.getChildFile (legal + presetExtension);
}

juce::Array<juce::File> BasslayerProcessor::getUserPresets() const
{
    auto files = presetFolder.findChildFiles (juce::File::findFiles, false, "*" + juce::String (presetExtension));
    files.sort();
    return files;
}

juce::File BasslayerProcessor::defaultPresetFolder()
{
   #if JUCE_MAC
    return juce::File ("~/Library/Audio/Presets/modularentity/Basslayer");
   #else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("modularentity/Basslayer/Presets");
   #endif
}

juce::String BasslayerProcessor::getPresetName() const   { return state.state.getProperty (presetProperty, "Custom").toString(); }
bool BasslayerProcessor::getKeepSteps() const            { return state.state.getProperty (keepStepsProperty, false); }
void BasslayerProcessor::setKeepSteps (bool keep)        { state.state.setProperty (keepStepsProperty, keep, nullptr); }

void BasslayerProcessor::rememberPreset()
{
    rememberedValues.clear();

    for (auto* p : getParameters())
        rememberedValues.push_back (p->getValue());

    rememberedSteps = packedSteps();
}

bool BasslayerProcessor::isPresetEdited() const
{
    if (editedWhenLoaded || rememberedSteps != packedSteps())
        return true;

    for (size_t i = 0; i < rememberedValues.size(); ++i)
        if (std::abs (rememberedValues[i] - getParameters()[(int) i]->getValue()) > 1.0e-5f
            && getParameters()[(int) i] != state.getParameter ("tune"))
            return true;

    return false;
}

//==============================================================================
juce::AudioProcessorEditor* BasslayerProcessor::createEditor() { return new BasslayerEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BasslayerProcessor(); }
