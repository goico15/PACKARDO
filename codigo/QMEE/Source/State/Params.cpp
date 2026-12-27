#include "Params.h"
using namespace juce;

const StringArray& pitchNames() { static const StringArray n { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; return n; }
static const StringArray majorNames { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }, minorNames { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "G#", "A", "Bb", "B" };

String keyName (int k) { return k < 0 ? String ("Unknown") : k < 12 ? majorNames[k] + " major" : minorNames[k - 12] + " minor"; }
String keySharp (int k) { return k < 0 ? String ("Unknown") : pitchNames()[k % 12] + (k < 12 ? " major" : " minor"); }
int relativeKey (int k) { return k < 0 ? -1 : k < 12 ? (k + 9) % 12 + 12 : (k - 12 + 3) % 12; }
String camelot (int k)
{
    if (k < 0) return "--";
    const int major = k < 12 ? k : relativeKey (k);             // C mayor = 8B y cada quinta suma 1
    return String ((major * 7 + 7) % 12 + 1) + (k < 12 ? "B" : "A");
}
String chordName (int c) { return c < 0 ? String ("N.C.") : pitchNames()[c % 12] + (c < 12 ? "" : "m"); }

AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    auto num = [&l] (const char* id, const char* name, float lo, float hi, float def, int decimals, const char* unit)
    {
        const String u (unit);
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (lo, hi, decimals == 0 ? 1.0f : 0.1f), def, AudioParameterFloatAttributes().withLabel (u)
            .withStringFromValueFunction ([decimals, u] (float v, int) { return (decimals == 0 ? String (roundToInt (v)) : String (v, decimals)) + (u == "%" ? "" : " ") + u; })
            .withValueFromStringFunction ([] (const String& t) { return t.replaceCharacter (',', '.').getFloatValue(); })));
    };
    auto toggle = [&l] (const char* id, const char* name, bool def, bool automatable)
    { l.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def, AudioParameterBoolAttributes().withAutomatable (automatable))); };

    l.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::source, 1 }, "Source", StringArray { "Live", "File" }, 0, AudioParameterChoiceAttributes().withAutomatable (false)));
    toggle (ids::analyze, "Analyze", true, true);
    toggle (ids::hold, "Hold", false, true);
    num (ids::history, "History", 4, 30, 12, 0, "s");
    num (ids::sensitivity, "Sensitivity", 0, 100, 65, 0, "%");
    num (ids::minBpm, "Min BPM", 40, 120, 40, 0, "BPM");
    num (ids::maxBpm, "Max BPM", 100, 220, 220, 0, "BPM");
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::tempoPref, 1 }, "Tempo Preference", StringArray { "Auto", "Half", "Double" }, 0, AudioParameterChoiceAttributes().withAutomatable (false)));
    num (ids::a4, "Reference A4", 430, 450, 440, 1, "Hz");
    toggle (ids::showChroma, "Show Chroma", true, false);
    toggle (ids::showGrid, "Show Beat Grid", true, false);
    toggle (ids::mascot, "Mascot", true, false);
    toggle (ids::performance, "Performance", false, false);
    return l;
}
