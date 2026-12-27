#pragma once
#include "Regions.h"

// Audio grabado. Posiciones en muestras absolutas del proyecto (a la frecuencia de la captura).
struct Capture
{
    juce::AudioBuffer<float> audio;
    double sampleRate = 0;
    juce::int64 origin = 0;
    std::atomic<int> length { 0 };

    double startSeconds() const { return sampleRate > 0 ? (double) origin / sampleRate : 0.0; }
    double seconds() const { return sampleRate > 0 ? length.load() / sampleRate : 0.0; }

    // Lectura cubica; en posiciones enteras devuelve la muestra exacta.
    float read (int ch, double pos) const
    {
        const double rel = pos - (double) origin;
        const double fl = std::floor (rel);
        const int i = (int) fl, len = length.load (std::memory_order_acquire);
        if (rel < 0 || i >= len) return 0.0f;
        const float* d = audio.getReadPointer (ch);
        const float t = (float) (rel - fl);
        if (t < 1.0e-5f) return d[i];
        auto at = [&] (int k) { return d[juce::jlimit (0, len - 1, k)]; };
        const float a = at (i - 1), b = at (i), c = at (i + 1), e = at (i + 2);
        return b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - e + t * (3 * (b - c) + e - a)));
    }
};

struct RegionSet { std::array<Region, RegionOps::maxRegions> items; int count = 0; };

// Cambia tono y formantes por separado (TD-PSOLA): recorta la voz periodo a periodo y la vuelve a
// armar con otra separacion (tono) u otra velocidad de lectura (formantes). Lee lo grabado, asi que
// puede mirar hacia adelante sin agregar latencia.
class VoiceShifter
{
public:
    void prepare (double sampleRate);
    void begin (juce::int64 pos);
    void render (juce::int64 pos, const Capture&, double ratio, float pitch, float formant, float* out2);
    juce::int64 expected = -1;

private:
    void spawn (const Capture&, double ratio, float pitch, float formant);
    float detect (const Capture&, double ratio, double centre);   // periodo en muestras; 0 = sin tono
    double align (const Capture&, double ratio, double from, double to, double range) const;

    static constexpr int ring = 16384;
    juce::AudioBuffer<float> ola;
    std::array<float, 640> dec {};
    double sr = 44100, nextOut = 0, source = 0, reach = 0;
    juce::int64 done = 0;
    bool voiced = false;
};

// Aplica las zonas al audio. Nada aca reserva memoria despues de prepare().
class FxEngine
{
public:
    void prepare (double sampleRate, int maxBlock);
    void process (float* const* ch, int numCh, int n, juce::int64 pos, bool running, double bpm,
                  const RegionSet&, const Capture*);
    int activeFx() const { return lastFx; }
    bool pitchIsUp() const { return pitchUp; }

private:
    void enter (const Region&);
    void render (float* const* ch, int numCh, int from, int to, juce::int64 pos, juce::int64 s, juce::int64 e,
                 const Region&, double bpm, const Capture*);
    void runDelay (float* const* ch, int numCh, int n);
    void runReverb (float* const* ch, int numCh, int n);

    double sr = 44100;
    VoiceShifter shifter;
    juce::AudioBuffer<float> modLine;           // chorus, flanger, vibrato
    int modPos = 0; bool pitchUp = false;
    std::array<float, 2> ic3 {}, ic4 {};
    int current = 0, lastFx = -1;
    float mix = 1;
    float gateEnv = 1, holdPhase = 1, cutoff = 1000;
    std::array<float, 2> held {}, ic1 {}, ic2 {}, tone {};

    juce::AudioBuffer<float> delaySend, reverbSend, delayLine;
    int writePos = 0, delayQuiet = 0, reverbQuiet = 0;
    bool delayOn = false, reverbOn = false;
    float delayTime = 0, delayTarget = 1000, feedback = 0, delayToneCoef = 1;
    std::array<float, 2> delayTone {};
    juce::Reverb reverb;
    juce::Reverb::Parameters reverbParams;
};
