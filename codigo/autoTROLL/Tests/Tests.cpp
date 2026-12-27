#include "../Source/UI/PluginEditor.h"
#include <juce_dsp/juce_dsp.h>
#include <iostream>
#include <complex>
using namespace juce;
using Buf = AudioBuffer<float>;

static int failures = 0;
static void check (bool ok, const String& what) { std::cout << (ok ? "[OK]    " : "[FALLA] ") << what << std::endl; if (! ok) ++failures; }
static double cents (double f, double ref) { return 1200.0 * std::log2 (f / ref); }
static double hz (double midi) { return 440.0 * std::exp2 ((midi - 69.0) / 12.0); }

// Vocal sintetica: armonicos con dos formantes fijos (700 y 1200 Hz) y tono libre en el tiempo.
static Buf sing (double sr, double seconds, std::function<double (double)> f0, float level = 0.2f)
{
    Buf b (2, (int) (seconds * sr)); double ph = 0; float top = 0;
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double f = f0 (i / sr); double x = 0; ph += f / sr; if (ph >= 1) ph -= 1;
        if (f > 0) for (int h = 1; h * f < 5000 && h < 60; ++h)
        {
            const double q = h * f, a = 0.08 / h + std::exp (-std::pow ((q - 700) / 200, 2)) * 0.6 + std::exp (-std::pow ((q - 1200) / 250, 2)) * 0.35;
            x += a * std::sin (MathConstants<double>::twoPi * h * ph + 0.4 * h);
        }
        b.setSample (0, i, (float) x); top = jmax (top, std::abs ((float) x));
    }
    if (top > 0) b.applyGain (0, 0, b.getNumSamples(), level / top);
    b.copyFrom (1, 0, b, 0, 0, b.getNumSamples()); b.applyGain (1, 0, b.getNumSamples(), 0.7f);
    return b;
}
static Buf noise (double sr, double seconds) { Buf b (2, (int) (sr * seconds)); Random r (5); for (int c = 0; c < 2; ++c) for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, (r.nextFloat() - 0.5f) * 0.4f); return b; }

using Settings = std::vector<std::pair<const char*, float>>;
struct Rig
{
    TrollProcessor p; double sr; MidiBuffer midi;
    Rig (double rate, const Settings& s, int channels = 2) : sr (rate)
    {
        if (channels == 1) { AudioProcessor::BusesLayout l; l.inputBuses.add (AudioChannelSet::mono()); l.outputBuses.add (AudioChannelSet::mono()); p.setBusesLayout (l); }
        for (auto& [id, v] : s) p.set (id, v);
        p.setRateAndBufferSizeDetails (sr, 1024); p.prepareToPlay (sr, 1024);
    }
    Buf run (const Buf& in, int block = 256, std::function<void (int)> each = {})      // block 0: tamanos al azar
    {
        Buf out (in); Random r (3);
        for (int i = 0; i < out.getNumSamples();)
        {
            const int n = jmin (out.getNumSamples() - i, block > 0 ? block : 1 + r.nextInt (1024));
            float* ch[2] { out.getWritePointer (0, i), out.getNumChannels() > 1 ? out.getWritePointer (1, i) : nullptr };
            Buf view (ch, out.getNumChannels(), n); p.processBlock (view, midi); i += n; if (each) each (i);
        }
        return out;
    }
};
static float maxDiff (const Buf& y, const Buf& x, int delay)     // y contra x retrasada
{
    float m = 0; for (int c = 0; c < y.getNumChannels(); ++c) for (int i = delay; i < y.getNumSamples(); ++i) m = jmax (m, std::abs (y.getSample (c, i) - x.getSample (c, i - delay))); return m;
}
static bool finite (const Buf& b) { for (int c = 0; c < b.getNumChannels(); ++c) for (int i = 0; i < b.getNumSamples(); ++i) if (! std::isfinite (b.getSample (c, i))) return false; return true; }

// Tono instantaneo (Hz) del fundamental cerca de f: fase de una DFT deslizante.
static std::vector<double> pitchTrack (const Buf& b, double sr, double f, double from, double to, double hop = 0.004)
{
    const int win = (int) (sr * jmax (0.024, 4.0 / f)), step = (int) (sr * hop); const float* d = b.getReadPointer (0); std::vector<double> out; std::complex<double> last;
    for (int at = (int) (from * sr); at + win < jmin (b.getNumSamples(), (int) (to * sr)); at += step)
    {
        std::complex<double> z; for (int i = 0; i < win; ++i) z += (double) d[at + i] * (0.5 - 0.5 * std::cos (MathConstants<double>::twoPi * i / win)) * std::polar (1.0, -MathConstants<double>::twoPi * f * (at + i) / sr);
        if (std::abs (last) > 0) out.push_back (f + std::arg (z * std::conj (last)) / (MathConstants<double>::twoPi * step / sr)); last = z;
    }
    return out;
}
static double mean (const std::vector<double>& v) { double s = 0; for (double x : v) s += x; return s / (double) jmax ((size_t) 1, v.size()); }
static double spread (const std::vector<double>& v, double ref) { double a = 1e9, b = -1e9; for (double x : v) { a = jmin (a, cents (x, ref)); b = jmax (b, cents (x, ref)); } return (b - a) * 0.5; }

struct Spec { double harmonic = 0, rest = 0, centroid = 0; };   // energia en armonicos, entre armonicos, y centro 300-2000 Hz
static Spec spectrum (const Buf& b, double sr, double f0, double from)
{
    const int order = 15, n = 1 << order; dsp::FFT fft (order); std::vector<float> d ((size_t) n * 2, 0.0f); const float* s = b.getReadPointer (0, (int) (from * sr));
    for (int i = 0; i < n; ++i) { const double w = MathConstants<double>::twoPi * i / n; d[(size_t) i] = s[i] * (float) (0.35875 - 0.48829 * std::cos (w) + 0.14128 * std::cos (2 * w) - 0.01168 * std::cos (3 * w)); }
    fft.performFrequencyOnlyForwardTransform (d.data()); Spec r; double cw = 0;
    for (int k = 20; k * sr / n < 5000; ++k)
    {
        const double f = k * sr / n, e = (double) d[(size_t) k] * d[(size_t) k], away = std::abs (f - std::round (f / f0) * f0);
        (away < 12 ? r.harmonic : r.rest) += e; if (f > 300 && f < 2000) { r.centroid += e * f; cw += e; }
    }
    r.centroid /= cw; return r;
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    const File outDir (argc > 1 ? String (argv[1]) : File::getCurrentWorkingDirectory().getFullPathName());
    const Settings hard { { ids::speed, 0 }, { ids::humanize, 0 } };

    // ---- retraso y transparencia
    for (double sr : { 44100.0, 48000.0, 96000.0 }) for (float q : { 0.0f, 1.0f })
    {
        const String tag = " (" + String ((int) sr) + (q > 0 ? ", High Quality)" : ", Low Latency)");
        const Buf ns = noise (sr, 1.0), vo = sing (sr, 1.5, [] (double) { return 187.0; });
        Rig a (sr, { { ids::quality, q } }); const int lat = a.p.getLatencySamples();
        Buf imp (2, 8192); imp.clear(); imp.setSample (0, 1000, 0.9f); imp.setSample (1, 1000, 0.9f); const Buf yi = a.run (imp); int at = 0; yi.getMagnitude (0, 8192);
        for (int i = 0; i < 8192; ++i) if (std::abs (yi.getSample (0, i)) > 0.5f) at = i;
        check (at - 1000 == lat, "latencia informada = medida: " + String (lat) + " muestras, " + String (1000.0 * lat / sr, 1) + " ms" + tag);
        Rig b (sr, { { ids::quality, q } }); check (exactlyEqual (maxDiff (b.run (ns), ns, lat), 0.0f), "ruido (consonantes) pasa identico" + tag);
        Rig c (sr, { { ids::quality, q }, { ids::bypass, 1 }, { ids::vibAmt, 100 } }); check (exactlyEqual (maxDiff (c.run (vo), vo, lat), 0.0f), "bypass identico" + tag);
        Rig d (sr, { { ids::quality, q }, { ids::strength, 0 } }); check (maxDiff (d.run (vo), vo, lat) < 1.0e-5f, "Strength 0 y Vibrato 0: voz identica" + tag);
    }
    { Rig m (44100, {}, 1); const Buf ns = noise (44100, 0.5); Buf one (1, ns.getNumSamples()); one.copyFrom (0, 0, ns, 0, 0, ns.getNumSamples()); check (m.p.getTotalNumInputChannels() == 1 && exactlyEqual (maxDiff (m.run (one), one, m.p.getLatencySamples()), 0.0f), "mono"); }

    // ---- detector y afinacion
    for (double sr : { 44100.0, 48000.0 })
    {
        double worstIn = 0, worstOut = 0, worstWobble = 0, worstClean = 1e9, worstLevel = 0; String where;
        for (int note = 39; note <= 82; ++note) for (double off : { -38.0, 31.0 })
        {
            const double f = hz (note + off / 100.0), goal = hz (note); const Buf x = sing (sr, 1.6, [f] (double) { return f; });
            Rig r (sr, hard); const Buf y = r.run (x);
            const double in = std::abs (r.p.engine.telemetry.midiIn * 100.0 - (note * 100.0 + off)); worstIn = jmax (worstIn, in);
            const auto t = pitchTrack (y, sr, goal, 0.3, 1.5); const double e = std::abs (cents (mean (t), goal)); if (e > worstOut) { worstOut = e; where = noteName (note); }
            worstWobble = jmax (worstWobble, spread (t, goal));
            const auto s = spectrum (y, sr, goal, 0.4); const double clean = 10 * std::log10 (s.harmonic / s.rest); worstClean = jmin (worstClean, clean);
            const int from = (int) (sr * 0.3), len = (int) sr; worstLevel = jmax (worstLevel, std::abs (20.0 * std::log10 (y.getRMSLevel (0, from, len) / x.getRMSLevel (0, from, len))));
        }
        const String tag = " a " + String ((int) sr);
        check (worstIn < 2.0, "detector D#2-A#5: error maximo " + String (worstIn, 2) + " cents" + tag);
        check (worstOut < 2.0, "afina 88 tonos desafinados: error maximo " + String (worstOut, 2) + " cents (" + where + ")" + tag);
        check (worstWobble < 6.0, "nota estable: oscilacion maxima " + String (worstWobble, 2) + " cents" + tag);
        check (worstClean > 25.0, "limpieza: armonicos sobre residuo, peor caso " + String (worstClean, 1) + " dB" + tag);
        check (worstLevel < 1.5, "volumen: cambio maximo " + String (worstLevel, 2) + " dB" + tag);
    }
    {
        const double sr = 44100; auto result = [&] (double midi, Settings s, double expect) { s.push_back ({ ids::speed, 0 }); s.push_back ({ ids::humanize, 0 }); Rig r (sr, s); return std::abs (cents (mean (pitchTrack (r.run (sing (sr, 1.2, [midi] (double) { return hz (midi); })), sr, hz (expect), 0.3, 1.1)), hz (expect))); };
        check (result (61.3, { { ids::scale, scaleMajor } }, 62) < 3 && result (60.8, { { ids::scale, scaleMajor } }, 60) < 3, "C mayor: C# va a D o a C");
        check (result (64.2, { { ids::scale, scaleMinor } }, 65) < 3 && result (63.2, { { ids::scale, scaleMinor } }, 63) < 3, "C menor: E no existe, D# si");
        check (result (59.0, { { ids::scale, scaleCustom }, { ids::noteMask, 1 << 9 } }, 57) < 4, "Custom con una sola nota (A)");
        check (result (69.18, { { ids::reference, 445 } }, 69 + 12 * std::log2 (445.0 / 440.0)) < 3, "Reference A4 = 445 Hz");
        check (result (45.2, { { ids::inputType, 1 } }, 45) < 3 && result (76.2, { { ids::inputType, 3 } }, 76) < 3 && result (57.2, { { ids::inputType, 2 } }, 57) < 3, "Input Type Low, Mid y High");
        Rig half (sr, { { ids::speed, 0 }, { ids::humanize, 0 }, { ids::strength, 50 } }); const double h = cents (mean (pitchTrack (half.run (sing (sr, 1.2, [] (double) { return hz (57.4); })), sr, hz (57.2), 0.3, 1.1)), hz (57));
        check (std::abs (h - 20) < 3, "Strength 50 %: 40 cents quedan en " + String (h, 1));

        const Buf x = sing (sr, 2.0, [] (double) { return hz (57.4); }); String times; bool ok = true;
        for (float ms : { 40.0f, 120.0f })
        {
            Rig r (sr, { { ids::speed, ms }, { ids::humanize, 0 } }); double when = 0, start = -1; r.run (x, 32, [&] (int i) { auto& t = r.p.engine.telemetry; if (start < 0 && t.voiced) start = i / sr; if (when <= 0 && start >= 0 && (t.midiIn - t.midiOut) > 0.4 * 0.632) when = i / sr - start; });
            ok = ok && std::abs (when * 1000 - ms) < ms * 0.15 + 4; times << " " << String (when * 1000, 0) << " ms";
        }
        check (ok, "Speed 40 y 120 ms: llega al 63 % en" + times);

        int bad = 0, total = 0, miss = 0; Rig g (sr, hard); const Buf gl = sing (sr, 5.0, [] (double t) { return 85.0 * std::pow (8.0, t / 5.0); });
        g.run (gl, 128, [&] (int i) { if (i < sr * 0.1) return; ++total; auto& t = g.p.engine.telemetry; if (! t.voiced) ++miss; else if (std::abs (t.midiIn - (69 + 12 * std::log2 (85.0 * std::pow (8.0, i / sr / 5.0) / 440.0))) > 1.0) ++bad; });
        check (bad == 0 && miss * 100 < total, "barrido 85-680 Hz: " + String (bad) + " saltos de octava, " + String (miss) + " perdidas de " + String (total));
        // Voz con ruido de fondo a 26 dB y saltos de nota
        Buf mel = sing (sr, 4.0, [] (double t) { const int n[] { 57, 60, 64, 69, 57, 52, 64, 45 }; return hz (n[(int) (t * 2) % 8] + 0.2); }); const Buf ns = noise (sr, 4.0); for (int c = 0; c < 2; ++c) mel.addFrom (c, 0, ns, c, 0, mel.getNumSamples(), 0.02f);
        Rig j (sr, hard); bad = total = 0; j.run (mel, 128, [&] (int i) { const int n[] { 57, 60, 64, 69, 57, 52, 64, 45 }; const double s = i / sr, into = std::fmod (s, 0.5); if (into < 0.06 || s >= 4.0) return; ++total; if (j.p.engine.telemetry.target != n[(int) (s * 2) % 8]) ++bad; });
        check (bad == 0, "melodia con saltos y ruido: nota correcta desde 60 ms, errores " + String (bad) + " de " + String (total));
        Rig q (sr, {}); int fake = 0; q.run (noise (sr, 3.0), 128, [&] (int) { if (q.p.engine.telemetry.voiced) ++fake; }); Buf z (2, 44100); z.clear(); q.run (z, 128, [&] (int i) { if (i > 4000 && q.p.engine.telemetry.voiced) ++fake; });
        check (fake == 0, "ruido y silencio: sin notas falsas (" + String (fake) + ")");
    }

    // ---- vibrato y Humanize
    for (double sr : { 44100.0, 48000.0 }) for (double midi : { 45.0, 57.0, 69.0 })
    {
        const Buf x = sing (sr, 3.0, [midi] (double) { return hz (midi + 0.25); }); Settings s = hard; s.push_back ({ ids::vibAmt, 80 }); s.push_back ({ ids::vibDepth, 50 }); s.push_back ({ ids::vibRate, 6.5f }); s.push_back ({ ids::vibOnset, 300 }); s.push_back ({ ids::vibRise, 200 });
        Rig r (sr, s); const Buf y = r.run (x); const auto t = pitchTrack (y, sr, hz (midi), 1.0, 2.9); const double m = mean (t), depth = spread (t, hz (midi));
        int ups = 0; double first = -1, last = 0; for (size_t i = 1; i < t.size(); ++i) if (t[i - 1] < m && t[i] >= m) { const double w = (double) i - (t[i] - m) / (t[i] - t[i - 1]); if (first < 0) first = w; else ++ups; last = w; }
        const double hop = (int) (sr * 0.004) / sr, rate = ups / ((last - first) * hop), early = spread (pitchTrack (y, sr, hz (midi), 0.1, 0.3), hz (midi));
        check (std::abs (depth - 40) < 5 && std::abs (rate - 6.5) < 0.05 && std::abs (cents (m, hz (midi))) < 3 && early < 5,
               "vibrato en " + noteName ((int) midi) + ": " + String (rate, 2) + " Hz, " + String (depth, 1) + " cents (pedido 6.5 y 40), quieto antes del onset " + String (early, 1) + " a " + String ((int) sr));
    }
    {
        const double sr = 44100; const Buf x = sing (sr, 3.0, [] (double t) { return hz (57.2 + 0.25 * std::sin (MathConstants<double>::twoPi * 5.5 * t)); }); double d[2];
        for (int i = 0; i < 2; ++i) { Rig r (sr, { { ids::speed, 5 }, { ids::humanize, i * 100.0f } }); d[i] = spread (pitchTrack (r.run (x), sr, hz (57), 1.0, 2.9), hz (57)); }
        check (d[1] > d[0] * 1.5, "Humanize: vibrato propio de 25 cents queda en " + String (d[0], 1) + " (0 %) y " + String (d[1], 1) + " (100 %)");
        const double f = hz (57.45); const Buf v = sing (sr, 1.6, [f] (double) { return f; }); Rig r (sr, hard); const double a = spectrum (v, sr, f, 0.4).centroid, b = spectrum (r.run (v), sr, hz (57), 0.4).centroid;
        check (std::abs (b / a - 1) < 0.03, "formantes conservados: centro " + String (a, 0) + " -> " + String (b, 0) + " Hz");
    }

    // ---- robustez
    for (double sr : { 44100.0, 48000.0 })
    {
        const Settings s { { ids::scale, scaleMinor }, { ids::vibAmt, 70 } }; Buf x = sing (sr, 3.0, [] (double t) { return std::fmod (t, 0.7) > 0.6 ? 0.0 : hz (52 + 7 * std::sin (t * 2)); });
        Rig ref (sr, s); const Buf y = ref.run (x, 256); bool same = true; for (int b : { 1, 32, 64, 128, 512, 1024, 0 }) { Rig r (sr, s); same = same && exactlyEqual (maxDiff (r.run (x, b), y, 0), 0.0f); }
        check (same, "suena identico con bloques de 1 a 1024 y variables a " + String ((int) sr));
        Rig r (sr, s); r.run (noise (sr, 0.7)); r.p.reset(); check (exactlyEqual (maxDiff (r.run (x), y, 0), 0.0f), "reset (stop/play) repite igual");
        MemoryBlock mb; ref.p.getStateInformation (mb); Rig c (sr, {}); c.p.setStateInformation (mb.getData(), (int) mb.getSize()); c.p.prepareToPlay (sr, 512);
        check (c.p.value (ids::scale) == (float) scaleMinor && exactlyEqual (maxDiff (c.run (x), y, 0), 0.0f), "estado guardado y cargado: suena identico");
        c.p.setStateInformation ("basura", 6); check (c.p.value (ids::scale) == (float) scaleMinor, "un estado roto se ignora");

        Rig w (sr, { { ids::vibAmt, 50 } }); const Buf hold = sing (sr, 2.0, [] (double) { return hz (57.3); }); auto jump = [] (const Buf& b, int from) { float m = 0; for (int i = from + 1; i < b.getNumSamples(); ++i) m = jmax (m, std::abs (b.getSample (0, i) - b.getSample (0, i - 1))); return m; };
        const Buf yw = w.run (hold, 256, [&] (int i) { w.p.set (ids::quality, (float) ((i / 8192) & 1)); w.p.set (ids::bypass, (float) ((i / 12800) & 1)); w.p.set (ids::vibAmt, (float) ((i / 256) % 100)); w.p.updateLatency(); });
        check (jump (yw, 2000) < jump (hold, 2000) * 1.6f, "mover calidad, bypass y Vibrato cantando: sin clics (" + String (jump (yw, 2000) / jump (hold, 2000), 2) + "x)");
        Buf n = noise (sr, 0.5); n.setSample (0, 5000, std::numeric_limits<float>::quiet_NaN()); n.setSample (1, 6000, std::numeric_limits<float>::infinity()); Rig e (sr, {}); check (finite (e.run (n)) && finite (e.run (x)), "NaN e infinito no lo rompen");
    }
    {
        String s; bool ok = true;
        for (float q : { 0.0f, 1.0f }) { Rig r (44100, { { ids::vibAmt, 100 }, { ids::quality, q } }); const Buf x = sing (44100, 10.0, [] (double t) { return hz (45 + 12 * std::sin (t)); }); double worst = 0, last = Time::getMillisecondCounterHiRes(); const double t0 = last;
            r.run (x, 256, [&] (int) { const double now = Time::getMillisecondCounterHiRes(); worst = jmax (worst, now - last); last = now; }); const double pc = (last - t0) / 100.0; ok = ok && pc < 5; s << String (pc, 2) << " % (peor bloque " << String (worst, 2) << " de 5.8 ms) "; }
        check (ok, "CPU de un nucleo, buffer 256: " + s);
    }

    // ---- presets, mascota, interfaz
    {
        TrollProcessor p; bool ok = p.currentPreset() == 0; for (int i = 0; i < (int) presets().size(); ++i) { p.applyPreset (i); ok = ok && p.currentPreset() == i; } p.set (ids::speed, 33); check (ok && p.currentPreset() == -1, "presets");
        MascotLogic m; MascotLogic::Input in; auto go = [&] (double s) { for (double t = 0; t < s; t += 0.0833) m.update (0.0833, in); };
        go (1); bool good = m.mood() == Mood::idle; in.voiced = in.signal = true; in.error = 2; go (1); good = good && m.mood() == Mood::inTune; in.amount = 0.3f; in.depth = 45; go (1); good = good && m.mood() == Mood::vibratoLight;
        in.amount = 0.7f; go (0.3); good = good && m.mood() == Mood::voidEnter; go (1.2); good = good && m.mood() == Mood::voidLoop; in.amount = 1; go (0.5); good = good && m.mood() == Mood::voidMax; in.amount = 0; go (0.5); good = good && m.mood() == Mood::voidExitMax; go (1.5); good = good && m.mood() == Mood::inTune;
        m.click (true); go (0.3); good = good && m.mood() == Mood::clickLaugh; go (1.2); in.voidOn = false; in.amount = 1; go (1); good = good && m.mood() == Mood::vibratoLight; in.bypass = true; go (0.2); good = good && m.mood() == Mood::bypass; in.performance = true; go (0.2); good = good && m.mood() == Mood::idle && m.frame() == 0;
        check (good, "mascota: estados, Void Mode, clic, bypass y Performance");
    }
    {
        const double sr = 44100; Rig r (sr, { { ids::scale, scaleMinor } }); r.p.applyPreset (4); std::unique_ptr<AudioProcessorEditor> ed (r.p.createEditor()); auto& c = dynamic_cast<TrollEditor*> (ed.get())->canvas;
        auto shot = [&] (const char* name, float scale = 1.0f) { const File f = outDir.getChildFile (name); f.deleteFile(); FileOutputStream s (f); check (s.openedOk() && PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, scale), s), String ("captura ") + name); };
        c.refresh (0.1); shot ("ui_vacio.png");
        const Buf x = sing (sr, 1.0, [] (double) { return hz (56.123); }); r.run (x); for (int i = 0; i < 6; ++i) { r.run (x); c.refresh (0.1); } shot ("ui_normal.png");
        r.p.applyPreset (5); r.p.set (ids::vibAmt, 100); for (int i = 0; i < 30; ++i) c.refresh (0.1); c.setAdvanced (true); shot ("ui_void_advanced.png");
        check (ed->getHeight() == 770, "Advanced agranda la ventana"); ed->setSize (760, 585); shot ("ui_min.png"); c.setAdvanced (false); check (ed->getWidth() == 760 && ed->getHeight() == 471, "Advanced se cierra");
        c.toggleNote (1); check ((int) r.p.value (ids::scale) == scaleCustom && r.p.activeMask() == (scaleMask (0, scaleMinor, 0) | 2), "clic en una nota pasa a Custom");
        for (int i = 0; i < 12; ++i) if ((r.p.activeMask() >> i) & 1) c.toggleNote (i); check (r.p.activeMask() != 0, "nunca quedan cero notas");
    }
    if (argc > 2)   // el .vst3 compilado, cargado como lo carga un DAW
    {
        VST3PluginFormat format; OwnedArray<PluginDescription> found; format.findAllTypesForFile (found, String (argv[2]));
        check (found.size() == 1 && found[0]->name == "autoTROLL" && found[0]->version == "0.1.0", "el host encuentra el VST3 autoTROLL 0.1.0");
        String error; auto inst = found.isEmpty() ? nullptr : format.createInstanceFromDescription (*found[0], 44100, 256, error); check (inst != nullptr, "el VST3 se instancia " + error);
        if (inst)
        {
            auto param = [&] (const String& n) -> AudioProcessorParameter* { for (auto* q : inst->getParameters()) if (q->getName (64) == n) return q; check (false, "falta el parametro " + n); return inst->getParameters()[0]; };
            param ("Speed")->setValueNotifyingHost (0); param ("Humanize")->setValueNotifyingHost (0);
            inst->setRateAndBufferSizeDetails (44100, 256); inst->prepareToPlay (44100, 256); check (inst->getLatencySamples() == PitchEngine::latencyFor (44100, false), "VST3 real: informa " + String (inst->getLatencySamples()) + " muestras de latencia");
            Buf y = sing (44100, 1.5, [] (double) { return hz (57.4); }); MidiBuffer midi; for (int i = 0; i + 256 <= y.getNumSamples(); i += 256) { float* ch[2] { y.getWritePointer (0, i), y.getWritePointer (1, i) }; Buf v (ch, 2, 256); inst->processBlock (v, midi); }
            const double e = cents (mean (pitchTrack (y, 44100, hz (57), 0.4, 1.4)), hz (57)); check (std::abs (e) < 2, "VST3 real: +40 cents quedan en " + String (e, 2));
            MemoryBlock mb; inst->getStateInformation (mb); param ("Speed")->setValueNotifyingHost (0.9f); inst->setStateInformation (mb.getData(), (int) mb.getSize()); check (param ("Speed")->getValue() < 0.01f, "VST3 real: guarda y carga estado");
            std::unique_ptr<AudioProcessorEditor> ed (inst->createEditorIfNeeded()); check (ed != nullptr && ed->getWidth() > 0, "VST3 real: abre su interfaz");
        }
    }
    std::cout << (failures == 0 ? "TODO OK" : "FALLAS: " + String (failures)) << std::endl;
    return failures;
}
