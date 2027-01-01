#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "BassEngine.h"

// A factory sound. Values are "id=value" pairs, and anything left out takes its default.
// Steps are 16 words: h or F for a half or full whoop, r for rise, s for slide, 2 to 4 for repeats, a dot for none.
struct FactoryPreset
{
    const char* category;
    const char* name;
    const char* values;
    const char* steps;
};

const std::vector<FactoryPreset>& getFactoryPresets();
basslayer::Lane parseSteps (const juce::String& words);
