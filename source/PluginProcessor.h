#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "BassEngine.h"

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

    juce::AudioProcessorValueTreeState state;

private:
    basslayer::Params readParams() const;
    void handleMidi (const juce::MidiMessage&, const basslayer::Params&);

    basslayer::BassEngine engine;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> outputGain;

    std::atomic<float> *tune, *whoopMode, *whoopDepth, *whoopTime, *whoopCurve, *whoopThr, *whoopDir,
                       *attack, *decay, *sustain, *release, *velLevel, *output;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BasslayerProcessor)
};
