#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <vector>

// Tonalidades: 0-11 mayores (C..B), 12-23 menores. Acordes: igual, -1 = sin acorde.
enum class Level { unknown, low, medium, high };
struct KeyCand { int key = -1; float score = 0; };
struct TempoCand { double bpm = 0; float score = 0; };
struct ChordEvent { int chord = -1; double time = 0; };

struct AnalyzerSettings
{
    float history = 12, sensitivity = 65, minBpm = 40, maxBpm = 220, a4 = 440; int tempoPref = 0;     // 0 auto, 1 mitad, 2 doble
    bool operator== (const AnalyzerSettings&) const = default;
};

struct Analysis       // foto completa para la interfaz; sin punteros
{
    static constexpr int viewSize = 800;            // 8 s, una columna cada 10 ms
    double seconds = 0;                             // audio analizado
    bool active = false, stale = false;             // hay senal / lo que se ve viene del tramo anterior
    std::array<KeyCand, 3> keys; Level keyLevel = Level::unknown;
    std::array<float, 12> chroma {}; bool tuningKnown = false; float tuningCents = 0;
    std::array<TempoCand, 4> tempos; int numTempos = 0; Level tempoLevel = Level::unknown; bool halfDouble = false;
    double beatPhase = 0;                           // segundo de un pulso previsto
    int meter = 0, chord = -1;                      // meter 0 = Unknown
    std::array<ChordEvent, 8> chords; int numChords = 0;
    double viewStart = 0, frameSeconds = 0.01; int viewFrames = 0;
    std::array<float, viewSize> waveMin {}, waveMax {};
    std::array<double, 160> onsets {}; int numOnsets = 0;
    int key() const { return keyLevel == Level::unknown ? -1 : keys[0].key; }
    double bpm() const { return tempoLevel == Level::unknown ? 0.0 : tempos[0].bpm; }
};

// Analiza audio en orden. El resultado depende solo de las muestras, no del tamano de bloque. Nunca corre en el hilo de audio.
class Analyzer
{
public:
    Analyzer (double sampleRate, double capacitySeconds, bool wholeFile);
    void push (const float* l, const float* r, int n, const AnalyzerSettings&);
    void newSegment();                  // descarta la historia, conserva lo mostrado hasta tener algo nuevo
    void clear();
    void evaluate (const AnalyzerSettings&);
    const Analysis& result() const { return res; }
    const std::vector<ChordEvent>& chordLog() const { return chords; }

private:
    using C = std::complex<float>;
    static constexpr int lowSize = 4096, lowHop = 1024, fineBins = 120, maxLag = 800;
    void envelopeFrame(); void chromaFrame(); void updateView();
    void evalKey(); void evalTempo(); void evalMeter (double period, double phaseFrame, int from, int to);
    double foldTuning (const float* fine, float& concentration) const;
    std::array<float, 12> fold (const float* fine, double tuning) const;
    double comb (double lag) const; double refine (double lag) const;
    float acfAt (double lag) const;
    std::vector<int> peaks (const std::vector<float>& e, int from, int to, float threshold) const;
    std::vector<float> novelty (int from, int to) const;
    float onsetThreshold() const { return 6.5f - 0.045f * set.sensitivity; }
    double frameTime (double frame) const { return ((frame + 1.0) * hop - onsetDelay) / sr; }

    const double sr; const bool file; AnalyzerSettings set;
    const int hop, envSize, envCap, decim; const double lowRate; const int lowCap;
    juce::dsp::FFT envFft, lowFft;
    std::vector<float> envWin, lowWin, fir; std::vector<int> bands; int lowBands = 0, midBands = 0;
    std::vector<C> envRing, lowRing, decRing, fftIn, fftOut; int envPos = 0, lowPos = 0, decPos = 0, hopCount = 0, decCount = 0, lowCount = 0;
    std::vector<float> prev1, prev2, now;
    std::vector<std::array<float, 3>> env; std::vector<float> wMin, wMax; juce::int64 envCount = 0;
    float curMin = 0, curMax = 0; double curPower = 0;
    std::vector<float> fine, fineWeight; juce::int64 lowCountTotal = 0;
    std::vector<float> acf;
    std::vector<ChordEvent> chords; int chordNow = -1, chordNext = -1, chordRepeat = 0;
    int quiet = 0, primed = 0; bool gated = false; double onsetDelay = 0;
    int keyPending = -1, keyVotes = 0, keyMiss = 0, tempoVotes = 0, tempoMiss = 0; double tempoPending = 0;
    double tuning = 0;
    Analysis res;
    friend struct AnalyzerProbe;
};
