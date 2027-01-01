#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "BassEngine.h"
#include <map>

class BasslayerProcessor final : public juce::AudioProcessor
{
public:
    BasslayerProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    basslayer::Params readParams() const;

    // Step lane. The interface writes it and the audio thread reads it, one packed byte per step.
    basslayer::Step getStep (int index) const;
    void setStep (int index, const basslayer::Step&);
    int getPlayingStep() const { return playingStep.load(); }   // -1 when the host is stopped
    int getLastNote() const { return lastNote.load(); }
    float getLastBpm() const { return lastBpm.load(); }
    float getBeatPosition() const { return beatPosition.load(); } // 0 to 1 through the beat, or -1

    // Presets hold every setting except Tune, plus the step lane unless the user keeps their own steps.
    void loadFactoryPreset (int index);
    bool loadUserPreset (const juce::File&);
    bool saveUserPreset (const juce::String& name);
    juce::File getUserPresetFile (const juce::String& name) const;
    juce::Array<juce::File> getUserPresets() const;
    juce::String getPresetName() const;
    bool isPresetEdited() const;
    bool getKeepSteps() const;
    void setKeepSteps (bool);
    static juce::File defaultPresetFolder();
    juce::File presetFolder = defaultPresetFolder();

    juce::AudioProcessorValueTreeState state;

private:
    basslayer::Lane readLane() const;
    basslayer::Transport readTransport() const;

    basslayer::BassEngine engine;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> outputGain;

    std::atomic<float> *tune, *whoopMode, *whoopDepth, *whoopTime, *whoopCurve, *whoopThr, *whoopDir,
                       *attack, *decay, *sustain, *release, *velLevel, *output,
                       *laneOn, *slideTime, *ratGate, *ratFade, *duckOn, *duckDepth, *duckHold, *duckRel,
                       *timbreOn, *drive, *asym, *fold, *follow, *clean, *tone, *h2, *h3, *h4, *h5,
                       *fmAmt, *fmRatio, *fmDecay, *fmSus, *crush, *crushBits, *crushRate, *crushLow, *crushHigh, *toneSlope, *wave, *topShelf, *topFrom, *topPunch, *topLength,
                       *noiseLevel, *noiseType, *noiseMode, *noiseDec, *noiseHP, *noiseLP,
                       *noiseDuck, *duckHigh, *duckXover,
                       *filterMode, *filterCut, *filterRes, *filterTrack, *filterHarm;

    struct LfoValues { std::atomic<float> *target, *shape, *rate, *depth; };
    std::array<LfoValues, 2> lfos {};

    std::array<std::atomic<juce::uint8>, basslayer::numSteps> steps {};
    std::atomic<int> playingStep { -1 }, lastNote { 33 };
    std::atomic<float> beatPosition { -1.0f }, lastBpm { 136.0f };

    void applyPreset (const juce::String& name, const std::map<juce::String, float>& values, const basslayer::Lane&);
    void rememberPreset();
    juce::String packedSteps() const;
    std::vector<float> rememberedValues;
    juce::String rememberedSteps;
    bool editedWhenLoaded = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BasslayerProcessor)
};
