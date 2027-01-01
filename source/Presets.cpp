#include "Presets.h"

const std::vector<FactoryPreset>& getFactoryPresets()
{
    static const std::vector<FactoryPreset> presets {
        { "Start", "Plain Sine", "", "" },

        { "Start", "Pulse", "timbreOn=1;output=-8.5", "" },

        { "Sub", "Ducked Sub",
          "duckOn=1;duckDepth=24;duckHold=60;duckRel=180;sustain=70;decay=200;whoopMode=0;output=-6", "" },

        { "Sub", "Grind Sub",
          "timbreOn=1;drive=30;asym=0;clean=0;follow=30;h2=60;h3=20;h4=35;tone=4000;filterMode=1;filterCut=160;filterRes=15;"
          "crush=40;crushBits=3;crushRate=16;crushLow=500;crushHigh=4500;duckOn=1;duckDepth=24;duckHold=70;duckHigh=6;"
          "sustain=50;decay=220;whoopMode=0;output=-5", "" },

        // The user's own patch from version 0.4. Only Output is changed, from -6 to -1 dB, to match the other presets
        { "Whoop", "Off-beat Whaap",
          "whoopMode=1;whoopDir=1;whoopDepth=13.7;whoopTime=212.637;whoopCurve=1.82;whoopThr=107;"
          "attack=0.8;decay=248.842;sustain=48.7;release=65.0845;slideTime=197.277;ratGate=40.2;ratFade=86.9;"
          "timbreOn=1;drive=36;asym=0;fold=4.2;follow=29.5;clean=0;tone=4319.21;"
          "noiseType=3;noiseMode=1;noiseLevel=11.1;noiseDec=15.6699;noiseHP=496.182;noiseLP=3498.68;"
          "filterMode=1;filterCut=147.627;filterRes=11.8;filterHarm=8;"
          "lfo1Target=2;lfo1Shape=1;lfo1Rate=2;lfo1Depth=8.9;lfo2Shape=2;lfo2Rate=0;lfo2Depth=48.8;"
          "h2=82.5;h3=21.6;h4=47;h5=72.9;fmRatio=5;fmDecay=31.2268;fmSus=65.3;"
          "duckOn=1;duckDepth=28.8;duckHold=119.4;duckRel=156.68;duckHigh=5.5;duckXover=192.673;noiseDuck=7.8;"
          "velLevel=12.9;output=-1;laneOn=1",
          ". hr s rs . . s hs r hr s rs . r s hs" },

        { "Whoop", "Whoop Accents", "timbreOn=1;laneOn=1;output=-8.5", ". . . . . . F . . . hr . . . F ." },

        { "Whoop", "Rise and Fall", "timbreOn=1;laneOn=1;whoopDepth=10;whoopTime=130;output=-8.5",
          ". . . . . . F . . . Fr . . . hr F" },

        { "Whoop", "Ratchet Roll", "timbreOn=1;laneOn=1;drive=14;whoopDepth=10;output=-8.5",
          ". . . . . . 3 . . . . 2 . . F 4" },

        { "Grind", "Raw Roller",
          "timbreOn=1;drive=20;fold=30;asym=35;clean=25;tone=3200;crush=35;crushBits=2.5;crushRate=24;crushLow=900;crushHigh=7000;"
          "whoopDepth=9;whoopTime=110;laneOn=1;output=-7", ". . . . . . . . . . . . . . h ." },

        { "Grind", "Harmonic Growl", "timbreOn=1;h2=35;h3=55;h4=20;h5=30;drive=8;asym=10;tone=2800;clean=45;output=-8.5", "" },

        { "Grind", "FM Metal", "timbreOn=1;fmAmt=45;fmRatio=3;fmDecay=70;fmSus=15;drive=10;tone=3500;clean=40;whoopDepth=10;output=-8.5", "" },

        { "Grind", "Crushed Steps",
          "timbreOn=1;drive=12;clean=50;tone=900;crush=60;crushBits=2;crushRate=8;crushLow=350;crushHigh=5000;decay=110;sustain=10;"
          "lfo1Target=6;lfo1Shape=4;lfo1Rate=3;lfo1Depth=25;output=-9", "" },

        { "Filter", "Acid Slides",
          "timbreOn=1;drive=20;asym=30;clean=10;tone=8000;filterMode=1;filterCut=500;filterRes=65;decay=180;sustain=35;"
          "lfo1Target=2;lfo1Shape=0;lfo1Rate=8;lfo1Depth=30;whoopDepth=7;slideTime=60;laneOn=1;output=-3",
          ". . . s . . h . . . s . . . . s" },

        { "Filter", "Half-bar Push",
          "timbreOn=1;drive=18;tone=6000;clean=20;filterMode=1;filterCut=420;filterRes=35;lfo1Target=2;lfo1Rate=6;lfo1Depth=40;"
          "sustain=45;output=-7", "" },

        { "Filter", "In-key Ring",
          "timbreOn=1;drive=26;asym=30;clean=60;tone=9000;filterMode=2;filterRes=80;filterTrack=1;filterHarm=5;"
          "lfo1Target=3;lfo1Shape=4;lfo1Rate=4;lfo1Depth=20;output=0", "" },

        { "Texture", "Crackle Bed",
          "timbreOn=1;noiseType=3;noiseMode=1;noiseLevel=30;noiseHP=700;noiseLP=6000;noiseDuck=20;duckOn=1;duckDepth=18;output=-8.5", "" },
    };

    return presets;
}

basslayer::Lane parseSteps (const juce::String& words)
{
    basslayer::Lane lane {};
    const auto tokens = juce::StringArray::fromTokens (words, false);

    for (int i = 0; i < juce::jmin (basslayer::numSteps, tokens.size()); ++i)
    {
        auto& step = lane[(size_t) i];

        for (auto c : tokens[i])
        {
            if (c == 'h')                  step.whoop = 1;
            else if (c == 'F')             step.whoop = 2;
            else if (c == 'r')             step.rise = true;
            else if (c == 's')             step.slide = true;
            else if (c >= '2' && c <= '4') step.repeat = (int) (c - '0');
        }
    }

    return lane;
}
