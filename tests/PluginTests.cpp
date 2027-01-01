// Tests the real plugin class with a pretend host: transport, step lane, saved state.
// PluginTests --snapshot file.png saves a picture of the interface instead.
#include "../source/PluginEditor.h"
#include "../source/Presets.h"
#include <iostream>

static int failures = 0;

static void check (bool ok, const juce::String& name, double got)
{
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << "  (" << got << ")\n";
    failures += ok ? 0 : 1;
}

struct Host final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    PositionInfo info;
};

struct Note { double step; int note, velocity; }; // velocity 0 ends the note

static std::vector<float> play (BasslayerProcessor& p, const std::vector<Note>& notes, double steps, bool playing, int block, double bar = 0)
{
    constexpr double sr = 48000.0, bpm = 136.0, perStep = 15.0 / bpm * sr;
    Host host;
    p.setPlayHead (&host);
    p.setPlayConfigDetails (0, 2, sr, block);
    p.prepareToPlay (sr, block);

    std::vector<float> out;
    const auto total = (int) (steps * perStep);

    for (int pos = 0; pos < total; pos += block)
    {
        host.info.setIsPlaying (playing);
        host.info.setBpm (bpm);
        host.info.setPpqPosition (bar * 4 + pos / perStep / 4);
        host.info.setPpqPositionOfLastBarStart (std::floor (bar + pos / perStep / 16) * 4);

        juce::AudioBuffer<float> audio (2, block);
        juce::MidiBuffer midi;

        for (auto& n : notes)
            if (const auto at = (int) std::ceil (n.step * perStep) - pos; at >= 0 && at < block)
                midi.addEvent (n.velocity > 0 ? juce::MidiMessage::noteOn (1, n.note, (juce::uint8) n.velocity)
                                              : juce::MidiMessage::noteOff (1, n.note), at);

        p.processBlock (audio, midi);
        out.insert (out.end(), audio.getReadPointer (0), audio.getReadPointer (0) + block);
    }

    p.setPlayHead (nullptr);
    out.resize ((size_t) total);
    return out;
}

static bool identical (double d) { return d <= 0.0; }

static double difference (const std::vector<float>& a, const std::vector<float>& b)
{
    double d = 0;
    for (size_t i = 0; i < juce::jmin (a.size(), b.size()); ++i) d = juce::jmax (d, (double) std::abs (a[i] - b[i]));
    return d;
}

static void set (BasslayerProcessor& p, const char* id, float value)
{
    auto* param = p.state.getParameter (id);
    param->setValueNotifyingHost (param->convertTo0to1 (value));
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    BasslayerProcessor p;

    // --snapshot file.png [preset number]
    if (argc >= 3 && juce::String (argv[1]) == "--snapshot")
    {
        if (argc == 4) p.loadFactoryPreset (juce::String (argv[3]).getIntValue());
        if (argc == 4) set (p, "wave", juce::String (argv[2]).contains ("saw") ? 2.0f : juce::String (argv[2]).contains ("shark") ? 1.0f : 0.0f);
        play (p, {}, 6.2, true, 512);
        std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
        juce::File file (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]));
        file.deleteFile();
        juce::FileOutputStream stream (file);
        juce::PNGImageFormat().writeImageToStream (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.5f), stream);
        return 0;
    }

    std::vector<Note> notes;
    for (int i = 0; i < 16; ++i) { notes.push_back ({ (double) i, 33 + (i * 5) % 12, 60 + (i * 37) % 67 }); notes.push_back ({ i + 0.9, 33 + (i * 5) % 12, 0 }); }

    const auto plain = play (p, notes, 16, false, 512);
    check (identical (difference (plain, play (p, notes, 16, true, 512))), "defaults sound the same stopped or playing", difference (plain, play (p, notes, 16, true, 512)));

    // Fill the lane, then check it is used, and only while the host plays
    set (p, "laneOn", 1);
    for (int i = 0; i < 16; ++i) p.setStep (i, { i % 3, i % 2 == 1, i % 5 == 2, i % 4 + 1 });
    const auto lane = play (p, notes, 16, true, 512);
    check (difference (plain, lane) > 0.1, "the lane changes the sound while playing", difference (plain, lane));
    check (identical (difference (plain, play (p, notes, 16, false, 512))), "the lane does nothing while stopped", difference (plain, play (p, notes, 16, false, 512)));

    set (p, "duckOn", 1);
    set (p, "slideTime", 123.0f);
    const auto full = play (p, notes, 16, true, 512);
    check (difference (lane, full) > 0.1, "the duck changes the sound", difference (lane, full));
    for (int block : { 32, 441, 2048 })
        check (difference (full, play (p, notes, 16, true, block)) < 1e-4, "same result with block size " + juce::String (block), difference (full, play (p, notes, 16, true, block)));
    check (difference (full, play (p, notes, 16, true, 512, 7)) < 1e-4, "same result in bar 8", difference (full, play (p, notes, 16, true, 512, 7)));

    set (p, "timbreOn", 1);
    set (p, "crush", 60.0f);
    set (p, "noiseLevel", 40.0f);
    const auto withTimbre = play (p, notes, 16, true, 512);
    check (difference (full, withTimbre) > 0.1, "the timbre section changes the sound", difference (full, withTimbre));
    for (int block : { 32, 441, 2048 })
        check (difference (withTimbre, play (p, notes, 16, true, block)) < 1e-4, "timbre is the same with block size " + juce::String (block), difference (withTimbre, play (p, notes, 16, true, block)));

    set (p, "filterMode", 1); set (p, "filterCut", 500.0f); set (p, "filterRes", 60.0f); set (p, "tone", 8000.0f);
    const auto filtered = play (p, notes, 16, true, 512);
    check (difference (withTimbre, filtered) > 0.05, "the filter changes the sound", difference (withTimbre, filtered));

    set (p, "noiseLevel", 0.0f); // noise is the one thing that differs from bar to bar
    set (p, "lfo1Target", 2); set (p, "lfo1Shape", 4); set (p, "lfo2Target", 9); set (p, "lfo2Rate", 7);
    const auto moving = play (p, notes, 16, true, 512);
    check (difference (filtered, moving) > 0.05, "the LFOs change the sound", difference (filtered, moving));
    check (difference (moving, play (p, notes, 16, true, 512, 4)) < 1e-4, "LFO movement is identical 4 bars later", difference (moving, play (p, notes, 16, true, 512, 4)));
    check (difference (moving, play (p, notes, 16, true, 512, 1)) > 0.01, "random movement varies from bar to bar", difference (moving, play (p, notes, 16, true, 512, 1)));
    for (int block : { 32, 441, 2048 })
        check (difference (moving, play (p, notes, 16, true, block)) < 1e-4, "LFOs are the same with block size " + juce::String (block), difference (moving, play (p, notes, 16, true, block)));

    set (p, "topShelf", 9.0f); set (p, "topPunch", 9.0f);
    const auto brighter = play (p, notes, 16, true, 512);
    check (difference (moving, brighter) > 0.02, "the top end changes the sound", difference (moving, brighter));
    set (p, "toneSlope", 1.0f);
    const auto gentle = play (p, notes, 16, true, 512);
    check (difference (brighter, gentle) > 0.005, "the Tone slope changes the sound", difference (brighter, gentle));
    check (difference (gentle, play (p, notes, 16, true, 32)) < 1e-4, "both are the same with block size 32", difference (gentle, play (p, notes, 16, true, 32)));

    set (p, "wave", 2.0f);
    const auto saw = play (p, notes, 16, true, 512);
    check (difference (gentle, saw) > 0.05, "the wave menu changes the sound", difference (gentle, saw));
    check (difference (saw, play (p, notes, 16, true, 32)) < 1e-4, "saw is the same with block size 32", difference (saw, play (p, notes, 16, true, 32)));

    // Save and recall into a fresh instance
    juce::MemoryBlock saved;
    p.getStateInformation (saved);
    BasslayerProcessor q;
    q.setStateInformation (saved.getData(), (int) saved.getSize());
    bool same = true;
    for (int i = 0; i < 16; ++i) same = same && q.getStep (i) == p.getStep (i);
    check (same, "steps are recalled", same);
    check (identical (difference (saw, play (q, notes, 16, true, 512))), "a recalled plugin sounds identical", difference (saw, play (q, notes, 16, true, 512)));

    // Factory presets: every name, setting and step must be real, and every sound safe and audible
    for (size_t i = 0; i < getFactoryPresets().size(); ++i)
    {
        const auto& preset = getFactoryPresets()[i];
        BasslayerProcessor f;
        f.loadFactoryPreset ((int) i);

        for (auto& pair : juce::StringArray::fromTokens (preset.values, ";", ""))
        {
            const auto* param = f.state.getParameter (pair.upToFirstOccurrenceOf ("=", false, false));
            const auto wanted = pair.fromFirstOccurrenceOf ("=", false, false).getFloatValue();
            if (param == nullptr || std::abs (param->convertFrom0to1 (param->getValue()) - wanted) > 0.06f + 0.001f * std::abs (wanted))
                check (false, juce::String (preset.name) + " setting " + pair, wanted);
        }

        std::vector<Note> line;
        for (int k = 0; k < 32; ++k) { line.push_back ({ (double) k, 33 + (k % 8 == 7 ? 3 : 0), k % 4 == 2 ? 120 : k % 4 == 0 ? 70 : 90 }); line.push_back ({ k + 0.9, 33 + (k % 8 == 7 ? 3 : 0), 0 }); }
        const auto x = play (f, line, 32, true, 512);
        double top = 0, energy = 0;
        for (auto v : x) { top = juce::jmax (top, (double) std::abs (v)); energy += v * v; }
        const auto rms = 10 * std::log10 (energy / (double) x.size());
        check (top > 0.1 && top < 1.0 && ! f.isPresetEdited() && f.getPresetName() == preset.name,
               juce::String (preset.name) + ": peak " + juce::String (20 * std::log10 (top), 1) + " dB, average dB", rms);
    }

    // User presets: save, change, reload. Tune and, on request, the steps are left alone.
    {
        BasslayerProcessor u;
        u.presetFolder = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("basslayer-test", "");
        u.loadFactoryPreset (4);
        set (u, "drive", 21.0f);
        set (u, "tune", -9.5f);
        check (u.isPresetEdited(), "changing a knob marks the preset as edited", 1);
        check (u.saveUserPreset ("My: whaap/1"), "a name with awkward characters saves", 1);
        check (! u.isPresetEdited() && u.getUserPresets().size() == 1, "saving clears the mark", u.getUserPresets().size());
        const auto before = play (u, notes, 16, true, 512);
        const auto file = u.getUserPresets()[0];
        u.loadFactoryPreset (0);
        check (std::abs (u.state.getRawParameterValue ("tune")->load() + 9.5f) < 0.01f, "presets leave Tune alone", u.state.getRawParameterValue ("tune")->load());
        const auto reloaded = u.loadUserPreset (file);
        const auto change = difference (before, play (u, notes, 16, true, 512));
        check (reloaded && change < 1.0e-4, "a reloaded preset sounds the same", change);
        u.setKeepSteps (true);
        u.loadFactoryPreset (0);
        check (u.getStep (1).whoop == 1, "keep steps works", u.getStep (1).whoop);

        juce::MemoryBlock set1;
        u.getStateInformation (set1);
        BasslayerProcessor w;
        w.setStateInformation (set1.getData(), (int) set1.getSize());
        check (w.getPresetName() == "Plain Sine" && w.getKeepSteps() && w.isPresetEdited() == u.isPresetEdited(), "preset name and options are saved in the set", 1);
        u.presetFolder.deleteRecursively();

        // The window opens at full size the first time, then at the size it was left
        {
            std::unique_ptr<juce::AudioProcessorEditor> first (u.createEditor());
            check (first->getWidth() == BasslayerPanel::designWidth, "window opens at full size", first->getWidth());
            first->setSize (1400, 935);
        }
        std::unique_ptr<juce::AudioProcessorEditor> second (u.createEditor());
        check (std::abs (second->getWidth() - 1400) < 2, "window size is remembered", second->getWidth());
    }

    // State from version 0.1: no steps and none of the new parameters. Loading it must also clear what was there.
    juce::XmlElement old ("Basslayer");
    for (auto [id, value] : { std::pair { "whoopMode", 1.0 }, { "decay", 300.0 }, { "output", -6.0 } })
    {
        auto* e = old.createNewChildElement ("PARAM");
        e->setAttribute ("id", id);
        e->setAttribute ("value", value);
    }
    juce::MemoryBlock oldState;
    juce::AudioProcessor::copyXmlToBinary (old, oldState);
    p.setStateInformation (oldState.getData(), (int) oldState.getSize());
    check (p.state.getRawParameterValue ("laneOn")->load() < 0.5f, "version 0.1 set loads with the lane off", 0);
    check (p.state.getRawParameterValue ("duckOn")->load() < 0.5f, "version 0.1 set loads with the duck off", 0);
    check (p.state.getRawParameterValue ("timbreOn")->load() < 0.5f, "version 0.1 set loads with the timbre off", 0);
    check (p.state.getRawParameterValue ("filterMode")->load() < 0.5f && p.state.getRawParameterValue ("lfo1Target")->load() < 0.5f, "version 0.1 set loads with the filter and LFOs off", 0);
    check (p.state.getRawParameterValue ("topPunch")->load() <= 0.0f && p.state.getRawParameterValue ("toneSlope")->load() < 0.5f, "version 0.1 set loads with a flat top end, at 24 dB", 0);
    check (p.state.getRawParameterValue ("wave")->load() < 0.5f, "version 0.1 set loads as a sine", 0);
    check (p.getStep (2) == basslayer::Step {}, "version 0.1 set loads with a blank lane", 0);
    check (std::abs (p.state.getRawParameterValue ("decay")->load() - 300.0f) < 0.01f, "version 0.1 settings are kept", p.state.getRawParameterValue ("decay")->load());

    std::cout << (failures == 0 ? "ALL PASSED\n" : "FAILURES\n");
    return failures == 0 ? 0 : 1;
}
