#pragma once
#include "../DSP/PitchEngine.h"
#include <juce_audio_processors/juce_audio_processors.h>

// IDs estables: no cambiarlos nunca, los proyectos de FL dependen de ellos.
namespace ids
{
    inline constexpr const char *key = "key", *scale = "scale", *noteMask = "noteMask", *inputType = "inputType", *speed = "speedMs", *humanize = "humanize",
        *strength = "strength", *vibAmt = "vibratoAmt", *vibRate = "vibratoRateHz", *vibDepth = "vibratoDepthCt", *vibOnset = "vibratoOnsetMs", *vibRise = "vibratoRiseMs",
        *reference = "referenceHz", *output = "outputDb", *quality = "quality", *bypass = "bypass", *voidMode = "voidMode", *performance = "performance";
}
enum Scale { scaleMajor, scaleMinor, scaleChromatic, scaleCustom };

struct Preset { const char* name; float speed, humanize, strength, vibrato, rate, depth, onset; };
const std::vector<Preset>& presets();
const juce::StringArray& noteNames();
juce::String noteName (int midi);
int scaleMask (int key, int scale, int customMask);
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
