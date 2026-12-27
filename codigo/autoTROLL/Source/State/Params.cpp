#include "Params.h"
using namespace juce;

const std::vector<Preset>& presets()
{
    static const std::vector<Preset> v {            //  ms  hum  str  vib  Hz   ct  onset
        { "Init", 12, 20, 100, 0, 6, 45, 80 },        { "Natural", 70, 65, 75, 0, 6, 45, 80 },       { "Clean", 25, 35, 100, 0, 6, 45, 80 },
        { "Hard Tune", 3, 0, 100, 0, 6, 45, 80 },     { "Melodic Vibrato", 12, 25, 100, 45, 6, 45, 100 }, { "Extreme Vibrato", 7, 10, 100, 90, 7.5f, 65, 30 } };
    return v;
}
const StringArray& noteNames() { static const StringArray n { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; return n; }
String noteName (int midi) { return noteNames()[((midi % 12) + 12) % 12] + String (midi / 12 - 1); }

int scaleMask (int key, int scale, int custom)
{
    if (scale == scaleChromatic) return 4095;
    if (scale == scaleCustom) return (custom & 4095) != 0 ? custom & 4095 : 4095;
    static const int major[] { 0, 2, 4, 5, 7, 9, 11 }, minor[] { 0, 2, 3, 5, 7, 8, 10 };
    int m = 0; for (int s : scale == scaleMajor ? major : minor) m |= 1 << ((key + s) % 12);
    return m;
}

AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    auto num = [&l] (const char* id, const char* name, float lo, float hi, float def, int decimals, const char* unit, float mid = 0)
    {
        NormalisableRange<float> r (lo, hi, decimals == 0 ? 1.0f : 0.1f); if (mid > 0) r.setSkewForCentre (mid);
        const String u (unit);
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def, AudioParameterFloatAttributes().withLabel (u)
            .withStringFromValueFunction ([decimals, u] (float v, int) { return (decimals == 0 ? String (roundToInt (v)) : String (v, decimals)) + (u == "%" ? "" : " ") + u; })
            .withValueFromStringFunction ([] (const String& t) { return t.replaceCharacter (',', '.').getFloatValue(); })));
    };
    auto choice = [&l] (const char* id, const char* name, StringArray items, int def, bool automatable = true)
    { l.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, def, AudioParameterChoiceAttributes().withAutomatable (automatable))); };
    auto toggle = [&l] (const char* id, const char* name, bool def, bool automatable)
    { l.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def, AudioParameterBoolAttributes().withAutomatable (automatable))); };

    choice (ids::key, "Key", noteNames(), 0);
    choice (ids::scale, "Scale", { "Major", "Minor", "Chromatic", "Custom" }, scaleChromatic);
    l.add (std::make_unique<AudioParameterInt> (ParameterID { ids::noteMask, 1 }, "Custom Notes", 1, 4095, 4095));
    choice (ids::inputType, "Input Type", { "Auto", "Low", "Mid", "High" }, 0);
    num (ids::speed, "Speed", 0, 200, 12, 0, "ms", 40);
    num (ids::humanize, "Humanize", 0, 100, 20, 0, "%");
    num (ids::strength, "Correction Strength", 0, 100, 100, 0, "%");
    num (ids::vibAmt, "Vibrato", 0, 100, 0, 0, "%");
    num (ids::vibRate, "Vibrato Rate", 2, 12, 6, 1, "Hz");
    num (ids::vibDepth, "Vibrato Depth", 0, 100, 45, 0, "ct");
    num (ids::vibOnset, "Vibrato Onset", 0, 600, 80, 0, "ms");
    num (ids::vibRise, "Vibrato Rise", 0, 400, 80, 0, "ms");
    num (ids::reference, "Reference A4", 430, 450, 440, 1, "Hz");
    num (ids::output, "Output", -12, 6, 0, 1, "dB");
    choice (ids::quality, "Quality", { "Low Latency", "High Quality" }, 0, false);
    toggle (ids::bypass, "Bypass", false, true);
    toggle (ids::voidMode, "Void Mode", true, false);
    toggle (ids::performance, "Performance", false, false);
    return l;
}
