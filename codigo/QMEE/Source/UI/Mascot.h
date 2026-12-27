#pragma once
#include <juce_core/juce_core.h>

// Mismo orden que las filas de animation_atlas.png (animation_states.json del kit). 8 cuadros de 120 ms por fila.
enum class Mood { idle, noSignal, listening, confused, keyFound, tempoFound, bothFound, keyChange, tempoChange, halfDouble, tooQuiet, clipping,
                  analyzingFile, fileDone, error, reset, tapTempo, click, tvScan, paused };

// Decide que animacion se ve. Solo mira resultados reales: nunca toca parametros ni audio.
class MascotLogic
{
public:
    struct Input { bool still = false, clip = false, failed = false, running = false, file = false, frozen = false, signal = false, quiet = false, unsure = false, halfDouble = false; int key = -1; double bpm = 0, beat = -1; };
    Mood mood() const { return current; }
    int frame() const { return beatFrame >= 0 && current == Mood::listening ? beatFrame : juce::jmin (7, (int) (time / 0.12)); }
    void trigger (Mood m) { if (! isStill && (m != Mood::click || cooldown <= 0)) { pending = m; hasPending = true; if (m == Mood::click) cooldown = 1.5; } }

    void update (double dt, const Input& in)
    {
        time += dt; cooldown = juce::jmax (0.0, cooldown - dt); party = juce::jmax (0.0, party - dt); isStill = in.still; clipWait = juce::jmax (0.0, clipWait - dt);
        beatFrame = in.beat >= 0 ? (int) (std::fmod (in.beat, 2.0) * 4.0) & 7 : -1;            // una vuelta cada dos pulsos
        // Que cambio de verdad desde la ultima vez
        Mood event = Mood::idle;
        const bool newKey = in.key >= 0 && in.key != lastKey, newBpm = in.bpm > 0 && (lastBpm <= 0 || std::abs (in.bpm / lastBpm - 1) > 0.03);
        if (newKey || newBpm) event = newKey && newBpm && lastKey < 0 && lastBpm <= 0 ? Mood::bothFound : newKey ? (lastKey < 0 ? Mood::keyFound : Mood::keyChange) : (lastBpm <= 0 ? Mood::tempoFound : Mood::tempoChange);
        lastKey = in.key; lastBpm = in.bpm > 0 ? (newBpm ? in.bpm : lastBpm) : 0;
        if (in.still) { go (Mood::idle); time = 0; hasPending = false; return; }
        if (in.failed && ! wasFailed) { wasFailed = true; restart (Mood::error); return; } wasFailed = in.failed;
        if (in.clip && clipWait <= 0) { clipWait = 4.0; restart (Mood::clipping); return; }
        if (hasPending) { hasPending = false; restart (pending); return; }
        if (event != Mood::idle && party <= 0 && ! in.frozen && ! in.file) { party = 4.0; restart (event); return; }
        const bool done = time >= 0.96; if (! loops() && ! done) return;                      // terminar lo empezado
        if (done && loops()) time = std::fmod (time, 0.96);
        go (in.running ? Mood::analyzingFile : in.failed ? Mood::confused : in.frozen ? Mood::paused : in.file ? Mood::idle : ! in.signal ? Mood::noSignal : in.quiet ? Mood::tooQuiet
            : in.halfDouble && in.key < 0 ? Mood::halfDouble : in.unsure ? Mood::confused : Mood::listening);
    }
private:
    bool loops() const { return current == Mood::idle || current == Mood::noSignal || current == Mood::listening || current == Mood::confused || current == Mood::halfDouble || current == Mood::tooQuiet || current == Mood::analyzingFile || current == Mood::paused; }
    void restart (Mood m) { current = m; time = 0; }
    void go (Mood m) { if (m != current) restart (m); }
    Mood current = Mood::idle, pending = Mood::idle; bool hasPending = false, isStill = false, wasFailed = false;
    double time = 0, cooldown = 0, party = 0, clipWait = 0, lastBpm = 0; int lastKey = -1, beatFrame = -1;
};
