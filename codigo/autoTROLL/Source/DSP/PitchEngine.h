#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <vector>

struct EngineParams
{
    int mask = 4095;                       // clases de nota permitidas, bit 0 = C
    float fMin = 70, fMax = 1000, a4 = 440;
    float speedMs = 12, humanize = 0.2f, strength = 1;
    float vibAmount = 0, vibRate = 6, vibDepth = 45, vibOnsetMs = 80, vibRiseMs = 80;
    bool highQuality = false;
};

// Audio -> interfaz, solo atomics.
struct Telemetry
{
    std::atomic<bool> voiced { false };
    std::atomic<float> midiIn { 0 }, midiOut { 0 }, confidence { 0 }, level { 0 };
    std::atomic<int> target { -1 };
};

/*  Corrector monofonico. Dos partes:
    - Detector: autocorrelacion normalizada (NSDF) cada ~3 ms sobre el pasado reciente.
    - Desplazador: TD-PSOLA causal. La salida es una sucesion de "granos" que leen la entrada a
      velocidad normal (se conservan duracion y formantes) y se funden entre si. Cada grano se
      centra en un pulso de la voz; la distancia entre centros fija el tono de salida.
      Sin voz, todos los granos leen a -latencia: la salida es la entrada retrasada, exacta. */
class PitchEngine
{
public:
    static int latencyFor (double sampleRate, bool highQuality) { return juce::roundToInt (sampleRate * (highQuality ? 0.020 : 0.005)); }

    void prepare (double sampleRate);
    void reset();
    // Reemplaza el audio por el corregido y deja en dry la entrada con el mismo retraso.
    void processSample (const float* in, float* wet, float* dry, int channels);
    void setParams (const EngineParams&);
    int latency() const { return delay; }
    Telemetry telemetry;

private:
    static constexpr int taps = 16, markCount = 64;
    struct Grain { double centre = 0, source = 0, cum = 0; juce::int64 base = 0; bool whole = true, voiced = false; std::array<float, taps> h {}; };

    float filt (juce::int64 at) const { return filtered[(size_t) (at & mask)]; }
    void analyse();
    float refine (int lag, float& score) const;
    void track (float dt);
    int nearestNote (float midi) const;
    void spawn();
    void place (Grain&, double centre, double source, bool isVoiced);
    float read (int ch, const Grain&) const;
    void startMarks();
    void advanceMarks();
    double markAt (juce::int64 j) const;
    double cumAt (juce::int64 j) const;
    std::pair<double, double> pulseOffset (double at) const;

    EngineParams p;
    double sr = 44100;
    int ringSize = 0; juce::int64 mask = 0, n = 0;
    std::array<std::vector<float>, 2> ring;
    std::vector<float> filtered, dec;
    std::vector<double> energy;
    int decim = 4, tick = 128, delay = 220, oldDelay = 220; float delayMix = 1;

    // filtros del detector
    double hpX = 0, hpY = 0; std::array<double, 4> lpState {};
    double hpA = 0, b0 = 0, a1 = 0, a2 = 0;
    float rawEnergy = 0, filtEnergy = 0, energyA = 0;

    // estado musical
    bool voiced = false; int voicedTicks = 0, jumpTicks = 0; float jumpPeriod = 0;
    double period = 0; float confidence = 0, midiIn = 0, corr = 0, slowMidi = 0, sustain = 0;
    int target = -1, candidate = -1, candidateTicks = 0;
    juce::int64 voiceStart = 0, lastVoiced = -1000000, targetSince = 0;
    float vibAmount = 0, vibRate = 6; double vibPhase = 0; juce::int64 vibVoice = -1;

    // marcas de pulso y granos
    std::array<double, markCount> markPos {}, markCum {};
    juce::int64 firstMark = 0, lastMark = -1;
    Grain a, b;
};
