#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <algorithm>
#include <array>
#include <vector>

enum FxType { fxGate, fxReverse, fxStutter, fxTapeStop, fxFilter, fxBitcrusher, fxDistortion, fxDelay, fxReverb,
              fxPitch, fxFormant, fxChorus, fxPhone, fxVibrato, fxFreeze, fxGlitch, fxFlanger, fxPan, numFx };

enum class Unit { none, percent, division, ms, hz, db, bits, mode, semitones, plain, slowHz, integer };

struct ParamDef { const char* name; Unit unit; float min, max, def; };

struct FxDef
{
    const char* name; const char* icon; juce::uint32 colour;
    std::array<ParamDef, 4> params;   // el ultimo siempre es MIX
};

inline const std::array<FxDef, numFx>& fxDefs()
{
    static const ParamDef none { nullptr, Unit::none, 0, 1, 0 };
    static const std::array<FxDef, numFx> defs { {
        { "GATE", "gate.png", 0xff39ff14, { { { "RATE", Unit::division, 0, 6, 4 }, { "LENGTH", Unit::percent, 5, 95, 50 }, { "SMOOTH", Unit::ms, 1, 40, 4 }, { "MIX", Unit::percent, 0, 100, 100 } } } },
        { "REVERSE", "reverse.png", 0xffa78bfa, { { none, none, none, { "MIX", Unit::percent, 0, 100, 100 } } } },
        { "STUTTER", "stutter.png", 0xff5eead4, { { { "RATE", Unit::division, 0, 6, 4 }, { "DECAY", Unit::percent, 0, 90, 0 }, { "PITCH", Unit::semitones, -12, 12, 0 }, { "MIX", Unit::percent, 0, 100, 100 } } } },
        { "TAPE STOP", "tape_stop.png", 0xfffbbf24, { { { "LENGTH", Unit::percent, 10, 100, 100 }, { "CURVE", Unit::plain, 0.5f, 4, 1 }, none, { "MIX", Unit::percent, 0, 100, 100 } } } },
        { "FILTER", "filter.png", 0xff60a5fa, { { { "MODE", Unit::mode, 0, 2, 0 }, { "CUTOFF", Unit::hz, 40, 16000, 900 }, { "RESO", Unit::percent, 0, 95, 20 }, { "MIX", Unit::percent, 0, 100, 100 } } } },
        { "BITCRUSHER", "bitcrusher.png", 0xfffb923c, { { { "BITS", Unit::bits, 2, 16, 8 }, { "S.RATE", Unit::hz, 500, 44100, 8000 }, none, { "MIX", Unit::percent, 0, 100, 100 } } } },
        { "DISTORTION", "distortion.png", 0xffff476b, { { { "DRIVE", Unit::db, 0, 40, 20 }, { "TONE", Unit::hz, 500, 18000, 8000 }, { "OUTPUT", Unit::db, -24, 12, 0 }, { "MIX", Unit::percent, 0, 100, 100 } } } },
        { "DELAY", "delay.png", 0xff84cc16, { { { "TIME", Unit::division, 0, 6, 2 }, { "FEEDBACK", Unit::percent, 0, 90, 45 }, { "TONE", Unit::hz, 500, 18000, 5000 }, { "MIX", Unit::percent, 0, 100, 40 } } } },
        { "REVERB", "reverb.png", 0xffc084fc, { { { "SIZE", Unit::percent, 0, 100, 70 }, { "DAMPING", Unit::percent, 0, 100, 40 }, { "WIDTH", Unit::percent, 0, 100, 100 }, { "MIX", Unit::percent, 0, 100, 40 } } } },
        { "PITCH SHIFT", "pitch_shift.png", 0xff38bdf8, { { { "PITCH", Unit::semitones, -12, 12, -5 }, { "FORMANT", Unit::semitones, -12, 12, 0 }, none, { "MIX", Unit::percent, 0, 100, 100 } } } },
        { "FORMANT SHIFT", "formant_shift.png", 0xffe879f9, { { { "FORMANT", Unit::semitones, -12, 12, -4 }, none, none, { "MIX", Unit::percent, 0, 100, 100 } } } },
        { "CHORUS", "chorus.png", 0xff2dd4bf, { { { "RATE", Unit::slowHz, 0.05f, 5, 0.8f }, { "DEPTH", Unit::percent, 0, 100, 50 }, { "WIDTH", Unit::percent, 0, 100, 100 }, { "MIX", Unit::percent, 0, 100, 100 } } } },
        { "PHONE", "phone.png", 0xfffb713c, { { { "CENTER", Unit::hz, 600, 3000, 1300 }, { "DRIVE", Unit::db, 0, 36, 12 }, none, { "MIX", Unit::percent, 0, 100, 100 } } } },
        { "VIBRATO", "vibrato.png", 0xfffacc15, { { { "RATE", Unit::slowHz, 0.5f, 12, 5 }, { "DEPTH", Unit::percent, 0, 100, 40 }, none, { "MIX", Unit::percent, 0, 100, 100 } } } },
        { "FREEZE", "freeze.png", 0xff93c5fd, { { { "SIZE", Unit::ms, 20, 300, 90 }, { "SPREAD", Unit::percent, 0, 100, 25 }, none, { "MIX", Unit::percent, 0, 100, 100 } } } },
        { "GLITCH", "glitch.png", 0xfff43f5e, { { { "RATE", Unit::division, 0, 6, 4 }, { "AMOUNT", Unit::percent, 0, 100, 80 }, { "SEED", Unit::integer, 0, 99, 7 }, { "MIX", Unit::percent, 0, 100, 100 } } } },
        { "FLANGER", "flanger.png", 0xff67e8f9, { { { "RATE", Unit::slowHz, 0.05f, 5, 0.3f }, { "DEPTH", Unit::percent, 0, 100, 70 }, { "FEEDBACK", Unit::percent, 0, 90, 50 }, { "MIX", Unit::percent, 0, 100, 100 } } } },
        { "STEREO PAN", "stereo_pan.png", 0xff22d3ee, { { { "RATE", Unit::division, 0, 6, 1 }, { "DEPTH", Unit::percent, 0, 100, 100 }, none, { "MIX", Unit::percent, 0, 100, 100 } } } },
    } };
    return defs;
}

constexpr int numDivisions = 7;
inline const char* divisionName (int i)
{
    static const char* n[] { "1/2", "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
    return n[juce::jlimit (0, numDivisions - 1, i)];
}
inline double divisionBeats (int i)
{
    static const double b[] { 2.0, 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
    return b[juce::jlimit (0, numDivisions - 1, i)];
}

// Zona pintada. Los tiempos son segundos absolutos del proyecto.
struct Region
{
    int id = 0, fx = 0;
    double start = 0, end = 0;
    std::array<float, 4> p {};
    float fadeMs = 8.0f;
    double length() const { return end - start; }
};
using Regions = std::vector<Region>;

namespace RegionOps
{
    constexpr double minLength = 0.02;
    constexpr int maxRegions = 256;

    inline Region make (int fx)
    {
        Region r; r.fx = fx;
        for (size_t i = 0; i < 4; ++i) r.p[i] = fxDefs()[(size_t) fx].params[i].def;
        return r;
    }
    inline int nextId (const Regions& v) { int m = 0; for (auto& r : v) m = juce::jmax (m, r.id); return m + 1; }
    inline void sort (Regions& v) { std::sort (v.begin(), v.end(), [] (auto& a, auto& b) { return a.start < b.start; }); }

    // Borra el rango [a,b): recorta, divide o elimina las zonas que toca.
    inline void carve (Regions& v, double a, double b, int exceptId = -1)
    {
        Regions out;
        int id = juce::jmax (nextId (v), exceptId + 1);
        for (auto& r : v)
        {
            if (r.id == exceptId || r.end <= a || r.start >= b) { out.push_back (r); continue; }
            Region left = r, right = r;
            left.end = a; right.start = b;
            const bool keepLeft = left.length() >= minLength, keepRight = right.length() >= minLength;
            if (keepLeft) out.push_back (left);
            if (keepRight) { if (keepLeft) right.id = id++; out.push_back (right); }
        }
        v = std::move (out);
        sort (v);
    }
    // Una sola zona por instante: la nueva reemplaza lo que hubiera debajo.
    inline int place (Regions& v, Region r)
    {
        if (r.length() < minLength) return 0;
        if (r.id == 0) r.id = nextId (v);
        carve (v, r.start, r.end, r.id);
        std::erase_if (v, [&] (auto& x) { return x.id == r.id; });
        if ((int) v.size() >= maxRegions) return 0;
        v.push_back (r);
        sort (v);
        return r.id;
    }
    inline int split (Regions& v, int id, double t)
    {
        for (auto& r : v)
            if (r.id == id && t - r.start >= minLength && r.end - t >= minLength)
            {
                Region right = r; right.start = t; right.id = nextId (v); r.end = t;
                v.push_back (right); sort (v); return right.id;
            }
        return 0;
    }
}

// Ajustes listos para usar.
struct Preset { const char* name; int fx; std::array<float, 4> p; float fadeMs; };
inline const std::vector<Preset>& presets()
{
    static const std::vector<Preset> list {
        { "Demon",            fxPitch,      { -7, -5, 0, 100 }, 15 }, { "Demon doble",      fxPitch,      { -12, -3, 0, 50 }, 15 },
        { "Angel",            fxPitch,      { 12, 2, 0, 45 }, 30 },   { "Ardilla",          fxPitch,      { 8, 6, 0, 100 }, 15 },
        { "Gigante",          fxFormant,    { -7, 0, 0, 100 }, 15 },  { "Voz chiquita",     fxFormant,    { 6, 0, 0, 100 }, 15 },
        { "Doble ancho",      fxChorus,     { 0.6f, 45, 100, 100 }, 30 }, { "Telefono",      fxPhone,      { 1300, 10, 0, 100 }, 8 },
        { "Megafono",         fxPhone,      { 1700, 30, 0, 100 }, 8 },    { "Radio rota",    fxBitcrusher, { 5, 5500, 0, 100 }, 8 },
        { "Bajo el agua",     fxFilter,     { 0, 350, 30, 100 }, 60 },    { "Stutter trap",  fxStutter,    { 6, 0, 0, 100 }, 3 },
        { "Stutter que cae",  fxStutter,    { 4, 25, -3, 100 }, 4 },      { "Frenada",       fxTapeStop,   { 100, 1, 0, 100 }, 4 },
        { "Eco dub",          fxDelay,      { 1, 65, 2500, 45 }, 10 },    { "Catedral",      fxReverb,     { 95, 20, 100, 50 }, 10 },
        { "Voz congelada",    fxFreeze,     { 110, 30, 0, 100 }, 30 },    { "Caos",          fxGlitch,     { 4, 100, 33, 100 }, 3 },
        { "8D",               fxPan,        { 0, 100, 0, 100 }, 60 } };
    return list;
}
