#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

// IDs estables: no cambiarlos nunca, los proyectos de FL dependen de ellos.
namespace ids
{
    inline constexpr const char *source = "sourceMode", *analyze = "analysisEnabled", *hold = "holdResults", *history = "historySeconds", *sensitivity = "sensitivity",
        *minBpm = "minBpm", *maxBpm = "maxBpm", *tempoPref = "tempoPref", *a4 = "tuningRefHz", *showChroma = "showChroma", *showGrid = "showBeatGrid",
        *mascot = "mascotEnabled", *performance = "performanceMode";
}
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

const juce::StringArray& pitchNames();              // C, C#, ... como en autoTROLL
juce::String keyName (int key);                     // "Bb minor"; "Unknown" si key < 0
juce::String keySharp (int key);                    // "A# minor", para buscarla en autoTROLL
juce::String camelot (int key);
int relativeKey (int key);
juce::String chordName (int chord);                 // "Am"; "N.C." si chord < 0
