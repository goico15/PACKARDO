#pragma once
#include <juce_core/juce_core.h>

// Mismo orden que las filas de animation_atlas.png (animation_states.json del kit).
enum class Mood { idle, listening, inTune, offPitch, correcting, hardTune, vibratoLight, voidEnter, voidLoop, voidMax, voidExit, voidExitMax, voidRedEyes,
                  bypass, clipping, unvoiced, clickLaugh, paperPlane, classBell, doze, inkSplat, eraser, aPlus, detention, voidMorph };

// Decide que animacion se ve. Solo mira: nunca toca parametros ni audio.
class MascotLogic
{
public:
    struct Input { bool performance = false, bypass = false, clip = false, voiced = false, signal = false, voidOn = true; float amount = 0, depth = 0, error = 0, shift = 0, speed = 12; };

    Mood mood() const { return current; }
    int frame() const { return juce::jmin (count() - 1, (int) (time / length())); }

    void click (bool voidOn)
    {
        if (cooldown > 0 || isStill) return;
        static constexpr Mood eggs[] { Mood::clickLaugh, Mood::paperPlane, Mood::classBell, Mood::aPlus, Mood::eraser, Mood::detention, Mood::inkSplat, Mood::voidMorph, Mood::voidRedEyes };
        egg = eggs[eggIndex++ % (voidOn ? 9 : 7)]; eggPending = true; cooldown = 2.5;
    }

    void update (double dt, const Input& in)
    {
        time += dt; cooldown = juce::jmax (0.0, cooldown - dt); clipHold = in.clip ? 1.0 : juce::jmax (0.0, clipHold - dt);
        quiet = in.signal ? 0.0 : quiet + dt; gap = in.voiced ? 0.0 : gap + dt;
        tuned = in.voiced && std::abs (in.error) < 10.0f ? tuned + dt : 0.0;
        isStill = in.performance;
        const bool done = time >= length() * count();
        if (done && loops()) time = std::fmod (time, length() * count());

        // Nivel Void con histeresis de 5 % y espera de 250 ms para bajar.
        const float eff = in.amount * in.depth; const bool singing = gap < 0.25 && in.voidOn;
        int want = 0;
        if (singing) want = in.amount >= (level == 2 ? 0.80f : 0.85f) && eff >= (level == 2 ? 30.0f : 35.0f) ? 2 : in.amount >= (level >= 1 ? 0.55f : 0.60f) && eff >= (level >= 1 ? 15.0f : 20.0f) ? 1 : 0;
        lower = want < level ? lower + dt : 0.0;

        if (in.performance) { go (Mood::idle); time = 0; level = 0; eggPending = false; return; }
        if (in.bypass) { level = 0; eggPending = false; go (Mood::bypass); return; }
        if (clipHold > 0) { eggPending = false; go (Mood::clipping); return; }
        if (eggPending) { eggPending = false; level = 0; go (egg); return; }
        if (! loops() && ! done) return;                                    // terminar lo empezado
        if (want > level) { const bool enter = level == 0; level = want; if (enter) { go (Mood::voidEnter); return; } }
        else if (want < level && lower >= 0.25) { const int old = level; level = want; if (want == 0) { go (old == 2 ? Mood::voidExitMax : Mood::voidExit); return; } }
        if (level > 0) { go (level == 2 ? Mood::voidMax : Mood::voidLoop); return; }
        if (in.voiced)
            go (in.amount > 0.10f ? Mood::vibratoLight : in.speed <= 3.0f ? Mood::hardTune : tuned >= 0.2 ? Mood::inTune : std::abs (in.shift) > 5.0f ? Mood::correcting : Mood::offPitch);
        else if (in.signal) go (gap < 0.15 ? current : gap < 0.8 ? Mood::unvoiced : Mood::listening);
        else go (quiet > 20.0 ? Mood::doze : quiet > 1.5 ? Mood::idle : loops() ? current : Mood::idle);
    }

private:
    bool loops() const { return current < Mood::voidEnter || current == Mood::voidLoop || current == Mood::voidMax || (current >= Mood::bypass && current <= Mood::unvoiced) || current == Mood::doze; }
    int count() const { return current == Mood::voidMorph ? 12 : 8; }
    double length() const { return current == Mood::voidMorph ? 0.115 : 0.1; }
    void go (Mood m) { if (m != current) { current = m; time = 0; } }
    Mood current = Mood::idle, egg = Mood::clickLaugh;
    double time = 0, cooldown = 0, clipHold = 0, quiet = 0, gap = 100, tuned = 0, lower = 0;
    int level = 0, eggIndex = 0; bool eggPending = false, isStill = false;
};
