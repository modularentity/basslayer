// Tests the real plugin class with a pretend host: transport, step lane, saved state.
// PluginTests --snapshot file.png saves a picture of the interface instead.
#include "../source/PluginEditor.h"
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

    if (argc == 3 && juce::String (argv[1]) == "--snapshot")
    {
        set (p, "laneOn", 1); set (p, "duckOn", 1);
        p.setStep (3, { 2, false, false, 1 }); p.setStep (6, { 1, true, false, 1 });
        p.setStep (7, { 0, false, true, 1 });  p.setStep (11, { 0, false, false, 3 }); p.setStep (15, { 2, false, true, 4 });
        if (juce::File (argv[2]).getFileName().contains ("on")) { set (p, "timbreOn", 1); set (p, "filterMode", 1); set (p, "filterCut", 600); set (p, "filterRes", 45); set (p, "lfo1Target", 2); set (p, "lfo1Depth", 40); set (p, "lfo2Target", 9); set (p, "lfo2Shape", 4); set (p, "tone", 6000); }
        play (p, {}, 6.2, true, 512);
        std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
        juce::File file (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]));
        file.deleteFile();
        juce::FileOutputStream stream (file);
        juce::PNGImageFormat().writeImageToStream (editor->createComponentSnapshot (editor->getLocalBounds()), stream);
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
    set (p, "sizzle", 40.0f);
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

    // Save and recall into a fresh instance
    juce::MemoryBlock saved;
    p.getStateInformation (saved);
    BasslayerProcessor q;
    q.setStateInformation (saved.getData(), (int) saved.getSize());
    bool same = true;
    for (int i = 0; i < 16; ++i) same = same && q.getStep (i) == p.getStep (i);
    check (same, "steps are recalled", same);
    check (identical (difference (moving, play (q, notes, 16, true, 512))), "a recalled plugin sounds identical", difference (moving, play (q, notes, 16, true, 512)));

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
    check (p.getStep (2) == basslayer::Step {}, "version 0.1 set loads with a blank lane", 0);
    check (std::abs (p.state.getRawParameterValue ("decay")->load() - 300.0f) < 0.01f, "version 0.1 settings are kept", p.state.getRawParameterValue ("decay")->load());

    std::cout << (failures == 0 ? "ALL PASSED\n" : "FAILURES\n");
    return failures == 0 ? 0 : 1;
}
