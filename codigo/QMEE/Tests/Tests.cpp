#include "../Source/UI/PluginEditor.h"
#include <cstring>
#include <iostream>
#include <new>
using namespace juce;
using Buf = AudioBuffer<float>;

// Cuenta reservas de memoria mientras corre el hilo de audio.
static thread_local bool watching = false; static std::atomic<int> allocations { 0 };
void* operator new (size_t n) { if (watching) ++allocations; if (auto* p = std::malloc (n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, size_t) noexcept { std::free (p); }

static int failures = 0;
static void check (bool ok, const String& what) { std::cout << (ok ? "[OK]    " : "[FALLA] ") << what << std::endl; if (! ok) ++failures; }
static void info (const String& what) { std::cout << "[INFO]  " << what << std::endl; }
static double hz (double midi) { return 440.0 * std::exp2 ((midi - 69.0) / 12.0); }

//============================================================================== senales conocidas
struct Song { std::vector<int> chords; double secs = 1.7, detune = 0; bool bass = true; float level = 0.12f; };    // acorde: 0-11 mayor, 12-23 menor
static void addNote (Buf& b, double sr, double from, double len, double midi, float amp)
{
    const double f = hz (midi); const int a = (int) (from * sr), n = (int) (len * sr);
    for (int h = 1; h <= 10 && h * f < 6000; ++h) { const double w = MathConstants<double>::twoPi * h * f / sr; for (int i = 0; i < n && a + i < b.getNumSamples(); ++i) { const double e = jmin (1.0, i / (0.01 * sr)) * jmin (1.0, (n - i) / (0.02 * sr)) * std::exp (-0.6 * i / sr); b.addSample (0, a + i, (float) (amp / h * e * std::sin (w * i + h))); } }
}
static void stereo (Buf& b, float right = 0.8f) { b.copyFrom (1, 0, b, 0, 0, b.getNumSamples()); b.applyGain (1, 0, b.getNumSamples(), right); }
static Buf play (double sr, double seconds, const Song& s)
{
    Buf b (2, (int) (sr * seconds)); b.clear();
    for (int i = 0; i * s.secs < seconds; ++i) { const int c = s.chords[(size_t) i % s.chords.size()], root = c % 12; const double t = i * s.secs, d = s.detune / 100.0;
        for (int n : { 0, c < 12 ? 4 : 3, 7 }) addNote (b, sr, t, s.secs, 60 + (root + n) % 12 + d, s.level); if (s.bass) addNote (b, sr, t, s.secs, 36 + root + d, s.level * 1.3f); }
    stereo (b); return b;
}
static void hit (Buf& b, double sr, double t, char kind, float v = 1.0f)
{
    static Random rnd (9); const int a = roundToInt (t * sr); double ph = 0; float last = 0; const double len = kind == 'k' ? 0.18 : kind == 's' ? 0.13 : kind == 'c' ? 0.004 : 0.04;
    for (int i = 0; i < (int) (len * 3 * sr) && a + i < b.getNumSamples(); ++i)
    {
        const double x = i / sr; float y; const float n = rnd.nextFloat() * 2 - 1;
        if (kind == 'k') { ph += (48 + 110 * std::exp (-x * 35)) / sr; y = (float) (0.7 * std::sin (MathConstants<double>::twoPi * ph) * std::exp (-x / 0.09)); }
        else if (kind == 's') y = (float) ((0.28 * n + 0.2 * std::sin (MathConstants<double>::twoPi * 190 * x)) * std::exp (-x / 0.05));
        else if (kind == 'c') y = (float) (0.6 * std::sin (MathConstants<double>::twoPi * 1500 * x) * std::exp (-x / 0.002));
        else { y = (float) (0.16 * (n - last) * std::exp (-x / 0.018)); last = n; }
        b.addSample (0, a + i, y * v);
    }
}
// Un renglon por instrumento, un caracter por semicorchea.
static Buf drums (double sr, double seconds, double bpm, const StringArray& rows, double swing = 0)
{
    Buf b (2, (int) (sr * seconds)); b.clear(); const double step = 15.0 / bpm;
    for (const auto& r : rows) { const String p = r.substring (1); for (int i = 0; i * step < seconds; ++i) if (const auto c = p[i % p.length()]; c != '.') hit (b, sr, i * step + (i % 2 ? swing * step : 0), (char) r[0], c == 'x' ? 1.0f : 0.5f); }
    stereo (b, 1.0f); return b;
}
static Buf noise (double sr, double seconds, float level = 0.2f) { Buf b (2, (int) (sr * seconds)); Random r (5); for (int c = 0; c < 2; ++c) for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, (r.nextFloat() * 2 - 1) * level); return b; }
static Buf mix (Buf a, const Buf& b, float g = 1) { for (int c = 0; c < 2; ++c) a.addFrom (c, 0, b, c, 0, jmin (a.getNumSamples(), b.getNumSamples()), g); return a; }
static Buf join (const Buf& a, const Buf& b) { Buf o (2, a.getNumSamples() + b.getNumSamples()); for (int c = 0; c < 2; ++c) { o.copyFrom (c, 0, a, c, 0, a.getNumSamples()); o.copyFrom (c, a.getNumSamples(), b, c, 0, b.getNumSamples()); } return o; }

static Analysis analyse (const Buf& b, double sr, AnalyzerSettings s = {}, bool file = false, std::function<void (const Analysis&, double)> each = {})
{
    Analyzer a (sr, file ? b.getNumSamples() / sr + 1 : 31.0, file);
    for (int i = 0; i < b.getNumSamples(); i += 1024) { a.push (b.getReadPointer (0, i), b.getReadPointer (1, i), jmin (1024, b.getNumSamples() - i), s); if (each) each (a.result(), i / sr); }
    if (file) a.evaluate (s); return a.result();
}
static String show (const Analysis& r)
{
    String t = keyName (r.key()); if (r.key() >= 0) t << " " << String (r.keys[0].score, 2) << " (2: " << keyName (r.keys[1].key) << " " << String (r.keys[1].score, 2) << ")";
    t << " | " << (r.bpm() > 0 ? String (r.bpm(), 2) : String ("Unknown")); for (int i = 0; i < r.numTempos; ++i) t << (i ? ", " : " [") << String (r.tempos[(size_t) i].bpm, 1) << ":" << String (r.tempos[(size_t) i].score, 2) << (i + 1 == r.numTempos ? "]" : ""); return t << " | " << r.meter;
}
static bool has (const Analysis& r, double bpm) { for (int i = 0; i < r.numTempos; ++i) if (std::abs (r.tempos[(size_t) i].bpm / bpm - 1) < 0.01) return true; return false; }

struct Rig
{
    QmeeProcessor p; double sr; MidiBuffer midi;
    explicit Rig (double rate, int channels = 2) : sr (rate)
    {
        if (channels == 1) { AudioProcessor::BusesLayout l; l.inputBuses.add (AudioChannelSet::mono()); l.outputBuses.add (AudioChannelSet::mono()); p.setBusesLayout (l); }
        p.setRateAndBufferSizeDetails (sr, 1024); p.prepareToPlay (sr, 1024);
    }
    Buf run (const Buf& in, int block = 256, bool wait = true)
    {
        Buf out (in); Random r (3); int since = 0;
        for (int i = 0; i < out.getNumSamples();)
        {
            const int n = jmin (out.getNumSamples() - i, block > 0 ? block : 1 + r.nextInt (1024)); float* ch[2] { out.getWritePointer (0, i), out.getNumChannels() > 1 ? out.getWritePointer (1, i) : nullptr };
            Buf v (ch, out.getNumChannels(), n); watching = true; p.processBlock (v, midi); watching = false; i += n; if (wait && (since += n) > 100000) { since = 0; p.waitUntilAnalyzed (20000); }
        }
        if (wait) p.waitUntilAnalyzed (20000); return out;
    }
};
static bool identical (const Buf& a, const Buf& b) { for (int c = 0; c < a.getNumChannels(); ++c) if (std::memcmp (a.getReadPointer (c), b.getReadPointer (c), sizeof (float) * (size_t) a.getNumSamples()) != 0) return false; return a.getNumSamples() == b.getNumSamples(); }

//============================================================================== grupos
static void audio()
{
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        Buf x = noise (sr, 3, 1.4f); x.setSample (0, 700, std::numeric_limits<float>::quiet_NaN()); x.setSample (1, 900, std::numeric_limits<float>::infinity()); x.setSample (0, 1000, 1.0e-40f); bool ok = true;
        for (int b : { 1, 64, 256, 1024, 0 }) { Rig r (sr); ok = ok && identical (r.run (x, b), x); } Rig f (sr); ok = ok && identical (f.run (x, 256, false), x);
        check (ok, "el audio sale bit a bit igual (con NaN, infinito y +3 dB) a " + String ((int) sr));
        Buf imp (2, 4096); imp.clear(); imp.setSample (0, 1000, 0.9f); Rig l (sr); const Buf y = l.run (imp); int at = -1; for (int i = 0; i < 4096; ++i) if (y.getSample (0, i) > 0.5f) at = i;
        check (at - 1000 == 0 && l.p.getLatencySamples() == 0, "latencia informada = medida = 0 muestras a " + String ((int) sr));
    }
    { Rig m (44100, 1); const Buf n = noise (44100, 1); Buf one (1, n.getNumSamples()); one.copyFrom (0, 0, n, 0, 0, n.getNumSamples()); check (m.p.getTotalNumInputChannels() == 1 && identical (m.run (one), one), "mono pasa igual"); }
    { Rig r (44100); for (auto [id, v] : { std::pair (ids::hold, 1.0f), std::pair (ids::analyze, 0.0f), std::pair (ids::source, 1.0f) }) r.p.set (id, v); const Buf n = noise (44100, 1); check (identical (r.run (n), n), "con Hold, Pausa y FILE el audio pasa igual"); }
    { allocations = 0; Rig r (44100); r.run (noise (44100, 3), 0, false); check (allocations == 0, "hilo de audio: " + String (allocations.load()) + " reservas de memoria"); }
    { Rig r (44100); const Buf n = noise (44100, 0.05f); for (int i = 0; i < 2000; ++i) r.run (n, 512, false); const bool over = r.p.overflows > 0; r.p.waitUntilAnalyzed (60000); info ("render 100x sin esperar: " + String (r.p.overflows.load()) + " bloques sin analizar"); static_cast<void> (over);
      r.run (drums (44100, 12, 120, { "kx...x...x...x...", "hx.x.x.x." })); check (std::abs (r.p.getResult().bpm() - 120) < 0.3, "despues de un desborde se recupera: " + show (r.p.getResult())); }
}

static void key24 (double sr)
{
    {
        int good = 0, top3 = 0, chords = 0; String bad; double when = 0;
        for (int k = 0; k < 24; ++k)
        {
            const int t = k % 12; const Song s { k < 12 ? std::vector<int> { t, (t + 5) % 12, (t + 7) % 12, t } : std::vector<int> { t + 12, (t + 5) % 12 + 12, (t + 7) % 12 + 12, t + 12 } }; double first = -1;
            const auto r = analyse (play (sr, 14, s), sr, {}, false, [&] (const Analysis& q, double at) { if (q.key() != k) first = -1; else if (first < 0) first = at; });
            if (r.key() == k) ++good; else bad << keyName (k) << "->" << keyName (r.key()) << " "; for (const auto& c : r.keys) if (c.key == k) ++top3; if (r.chord == s.chords[8 % 4]) ++chords; when = jmax (when, first);
        }
        check (good == 24, "24 tonalidades (I-IV-V-I / i-iv-v-i): " + String (good) + " bien, " + String (top3) + " entre las 3 primeras, estable desde " + String (when, 1) + " s como mucho, a " + String ((int) sr) + " " + bad); check (chords == 24, "acorde actual: " + String (chords) + " de 24");
    }
}
static void keyLoops (int from)
{
    const double sr = 44100; int rel = 0, exact = 0, loops = 0; String list;
    for (int t = from; t < from + 6; ++t) for (auto [deg, k] : { std::pair (std::vector<int> { 9 + 12, 5, 0, 7 }, 9 + 12), std::pair (std::vector<int> { 0, 7, 9 + 12, 5 }, 0), std::pair (std::vector<int> { 9 + 12, 7, 5, 4 }, 9 + 12), std::pair (std::vector<int> { 9 + 12, 2 + 12, 4, 9 + 12 }, 9 + 12) })
    {
        std::vector<int> c; for (int d : deg) c.push_back ((d % 12 + t) % 12 + d / 12 * 12); const int want = (k % 12 + t) % 12 + k / 12 * 12; const auto r = analyse (play (sr, 14, { c }), sr); ++loops;
        if (r.key() == want) ++exact; if (r.key() == want || r.key() == relativeKey (want)) ++rel; if (t == from) list << " / " << show (r);
    }
    info ("loops de 4 acordes (vi-IV-I-V, I-V-vi-IV, i-VII-VI-V, i-iv-V-i): " + String (exact) + " de " + String (loops) + " exactas, " + String (rel) + " exacta o relativa" + list); check (rel >= loops * 9 / 10, "loops ambiguos: tonalidad correcta o su relativa");
}
static void keyMore()
{
    const double sr = 44100; const auto beat = drums (sr, 14, 142, { "kx.....x...x.....", "s........x.......", "hx.x.x.x.x.x.xxxx" });
    { int ok = 0; String s; for (int k : { 0, 3, 7, 14, 18, 21 }) { const int t = k % 12; const auto r = analyse (mix (play (sr, 14, { k < 12 ? std::vector<int> { t, (t + 5) % 12, (t + 7) % 12, t } : std::vector<int> { t + 12, (t + 5) % 12 + 12, (t + 7) % 12 + 12, t + 12 } }), beat), sr); if (r.key() == k) ++ok; else s << keyName (k) << "->" << show (r) << " "; } check (ok == 6, "con bateria encima: " + String (ok) + " de 6 " + s); }
    { const Song s { { 0, 5, 7, 0 }, 1.7, 32 }; const auto r = analyse (play (sr, 14, s), sr); check (r.key() == 0 && r.tuningKnown && std::abs (r.tuningCents - 32) < 5, "musica desafinada +32 cents: " + keyName (r.key()) + ", mide " + String (r.tuningCents, 1));
      AnalyzerSettings a; a.a4 = 432; const auto q = analyse (play (sr, 14, { { 0, 5, 7, 0 }, 1.7, 1200 * std::log2 (432 / 440.0) }), sr, a); check (q.key() == 0 && std::abs (q.tuningCents) < 5, "Reference A4 = 432 Hz: desvio " + String (q.tuningCents, 1)); }
    { Buf b = play (sr, 14, { { 0, 5, 7, 0 } }); for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (1, i, -b.getSample (0, i)); check (analyse (b, sr).key() == 0, "canales en contrafase: se detecta igual"); }
    { const auto n = analyse (noise (sr, 14), sr); check (n.key() < 0 && n.chord < 0, "ruido: " + show (n)); const auto d = analyse (beat, sr); check (d.key() < 0, "bateria sola: " + show (d)); Buf z (2, (int) sr * 6); z.clear(); const auto s = analyse (z, sr); check (s.key() < 0 && s.bpm() <= 0 && ! s.active, "silencio: " + show (s));
      Buf one (2, (int) sr * 10); one.clear(); addNote (one, sr, 0, 10, 57, 0.3f); stereo (one); const auto o = analyse (one, sr); check (o.key() < 0, "una sola nota no alcanza: " + show (o)); const auto q = analyse (play (sr, 14, { { 0, 5, 7, 0 }, 1.7, 0, true, 0.002f }), sr); check (q.key() == 0, "muy bajito (-50 dB): " + show (q)); }
    { int changes = 0, last = -1; double when = 0; analyse (join (play (sr, 15, { { 0, 5, 7, 0 } }), play (sr, 20, { { 6, 11, 1, 6 } })), sr, {}, false, [&] (const Analysis& r, double t) { if (r.key() != last) { ++changes; last = r.key(); when = t; } }); check (last == 6 && changes <= 4, "modula de C a F#: termina en " + keyName (last) + " a los " + String (when - 15, 1) + " s, " + String (changes) + " cambios en total"); }
    bool cam = true; const char* const table[] { "8B", "3B", "10B", "5B", "12B", "7B", "2B", "9B", "4B", "11B", "6B", "1B", "5A", "12A", "7A", "2A", "9A", "4A", "11A", "6A", "1A", "8A", "3A", "10A" };
    for (int k = 0; k < 24; ++k) cam = cam && camelot (k) == table[k] && relativeKey (relativeKey (k)) == k && camelot (relativeKey (k)).dropLastCharacters (1) == camelot (k).dropLastCharacters (1); check (cam, "tabla Camelot del kit y relativas");
}

static void clicks (double sr)
{
    {
        double worst = 0, phase = 0, grid = 0, when = 0; int good = 0, total = 0; String bad;
        for (double bpm : { 42.0, 60.0, 71.0, 85.5, 90.0, 100.0, 113.3, 120.0, 128.0, 142.0, 150.0, 174.0, 200.0, 218.0 })
        {
            Buf b (2, (int) sr * 14); b.clear(); for (double t = 0.004; t < 14; t += 60 / bpm) hit (b, sr, t, 'c'); stereo (b, 1.0f); double first = -1; const auto r = analyse (b, sr, {}, false, [&] (const Analysis& q, double t) { if (q.bpm() > 0 && first < 0) first = t; }); ++total; when = jmax (when, first);
            if (std::abs (r.bpm() / bpm - 1) < 0.02) { ++good; worst = jmax (worst, std::abs (r.bpm() - bpm)); auto off = [&] (double t) { const double q = (t - 0.004) * bpm / 60; return std::abs (q - std::round (q)) * 60000 / bpm; }; for (int i = 0; i < r.numOnsets; ++i) phase = jmax (phase, off (r.onsets[(size_t) i])); grid = jmax (grid, off (r.beatPhase)); } else bad << String (bpm, 1) << "->" << show (r) << " ";
        }
        check (good == total && worst < 0.15, "metronomo 42-218 BPM: " + String (good) + " de " + String (total) + ", error maximo " + String (worst, 3) + " BPM, primer dato a " + String (when, 1) + " s, a " + String ((int) sr) + " " + bad); check (phase < 12 && grid < 12, "golpes marcados a " + String (phase, 1) + " ms y pulsos a " + String (grid, 1) + " ms de los reales como mucho");
    }
}
static void rhythms()
{
    const double sr = 44100; struct P { const char* name; double bpm; StringArray rows; int meter; double swing = 0; };
    const std::vector<P> ps { { "house", 126, { "kx...x...x...x...", "s....x.......x...", "h..x...x...x...x." }, 4 }, { "boom bap", 92, { "kx......xx.......", "s....x.......x...", "hx.x.x.x.x.x.x.x." }, 4 }, { "boom bap swing", 90, { "kx......xx.......", "s....x.......x...", "hxoxoxoxoxoxoxoxo" }, 4, 0.33 },
        { "trap", 142, { "kx.....x...x.....", "s........x.......", "hx.x.x.x.x.x.xxxx" }, 4 }, { "reggaeton", 95, { "kx...x...x...x...", "s...x..x....x..x.", "hx.x.x.x.x.x.x.x." }, 4 }, { "drum and bass", 174, { "kx.........x.....", "s....x.......x...", "hx.x.x.x.x.x.x.x." }, 4 }, { "vals", 150, { "kx...........", "h....x...x...", "s....o...o..." }, 3 }, { "rock 3/4", 110, { "kx...........", "s....x...x...", "hx.x.x.x.x.x." }, 3 } };
    int main = 0, any = 0, meters = 0; for (const auto& p : ps) { const auto r = analyse (drums (sr, 16, p.bpm, p.rows, p.swing), sr); const bool m = std::abs (r.bpm() / p.bpm - 1) < 0.01, a = has (r, p.bpm); main += m; any += a; meters += r.meter == p.meter; info (String (p.name) + " " + String (p.bpm, 0) + ": " + show (r)); }
    check (main >= 7, "ritmos: BPM principal correcto en " + String (main) + " de " + String (ps.size())); check (any == (int) ps.size(), "ritmos: el BPM correcto esta entre las opciones en " + String (any)); info ("compas correcto en " + String (meters) + " de " + String (ps.size())); { int wrong = 0; for (const auto& p : ps) { const auto r = analyse (drums (sr, 16, p.bpm, p.rows, p.swing), sr); if (r.meter != 0 && r.meter != p.meter) ++wrong; } check (wrong == 0, "compas: nunca uno equivocado (" + String (wrong) + ")"); }
    { const auto b = drums (sr, 16, 142, ps[3].rows); AnalyzerSettings h; h.tempoPref = 1; const auto a = analyse (b, sr, h); h.tempoPref = 0; h.maxBpm = 100; const auto c = analyse (b, sr, h); check (std::abs (a.bpm() - 71) < 0.3 && std::abs (c.bpm() - 71) < 0.3, "142: 'Preferir la mitad' da " + String (a.bpm(), 1) + ", Max BPM 100 da " + String (c.bpm(), 1)); }
    { Buf b (2, (int) sr * 14); b.clear(); for (double t = 0; t < 14; t += 0.5) hit (b, sr, t, 'c'); stereo (b, 1.0f); check (analyse (b, sr).meter == 0, "metronomo parejo: compas Unknown"); }
    check (analyse (noise (sr, 14), sr).bpm() <= 0, "ruido: sin BPM, " + show (analyse (noise (sr, 14), sr)));
    { Buf pad (2, (int) sr * 14); pad.clear(); for (int n : { 48, 60, 64, 67 }) for (int i = 0; i < pad.getNumSamples(); ++i) pad.addSample (0, i, (float) (0.1 * jmin (1.0, i / sr) * std::sin (MathConstants<double>::twoPi * hz (n) * i / sr))); stereo (pad); const auto r = analyse (pad, sr); check (r.bpm() <= 0, "colchon sostenido: sin BPM, " + show (r)); }
    { Buf b (2, (int) sr * 14); b.clear(); Random q (4); for (double t = 0.2; t < 14; t += 0.12 + q.nextDouble() * 0.9) hit (b, sr, t, 'c'); stereo (b, 1.0f); const auto r = analyse (b, sr); check (r.tempoLevel <= Level::low, "golpes al azar: sin BPM o score bajo, " + show (r)); }
    { double last = 0, when = 0; int changes = 0; const auto r = analyse (join (drums (sr, 15, 100, ps[0].rows), drums (sr, 25, 128, ps[0].rows)), sr, {}, false, [&] (const Analysis& q, double t) { if (std::abs (q.bpm() - last) > 2) { ++changes; last = q.bpm(); when = t; } }); check (std::abs (r.bpm() - 128) < 0.3 && changes <= 4, "cambio de 100 a 128: llega en " + String (when - 15, 1) + " s, " + String (changes) + " cambios"); }
    { const auto r = analyse (mix (play (sr, 20, { { 9 + 12, 5, 0, 7 }, 60.0 / 142 * 4 }), drums (sr, 20, 142, ps[3].rows)), sr); check (std::abs (r.bpm() - 142) < 0.3, "acordes con trap 142: " + show (r)); }
}

static void robust (double sr)
{
    {
        const Buf x = mix (play (sr, 12, { { 9 + 12, 5, 0, 7 } }), drums (sr, 12, 142, { "kx.....x...x.....", "s........x.......", "hx.x.x.x.x.x.xxxx" })); Rig a (sr); a.run (x, 256); const auto r = a.p.getResult(); bool same = r.key() >= 0 && r.bpm() > 0;
        auto equal = [] (const Analysis& p, const Analysis& q) { bool e = p.key() == q.key() && exactlyEqual (p.bpm(), q.bpm()) && p.chroma == q.chroma && p.waveMax == q.waveMax && p.onsets == q.onsets && p.numOnsets == q.numOnsets && p.chord == q.chord && p.meter == q.meter && exactlyEqual (p.beatPhase, q.beatPhase); for (size_t i = 0; i < 3; ++i) e = e && exactlyEqual (p.keys[i].score, q.keys[i].score); return e; };
        for (int b : { 1, 32, 64, 128, 512, 1024, 0 }) { Rig c (sr); c.run (x, b); same = same && equal (c.p.getResult(), r); } check (same, "analisis identico con bloques de 1 a 1024 y variables a " + String ((int) sr) + ": " + show (r));

        a.p.set (ids::hold, 1); a.run (play (sr, 14, { { 1, 6, 8, 1 } })); check (equal (a.p.getResult(), r), "Hold congela"); a.p.set (ids::hold, 0); a.run (play (sr, 2, { { 1, 6, 8, 1 } })); check (a.p.getResult().key() == 1, "al soltar Hold aparece lo nuevo: " + keyName (a.p.getResult().key()));
        a.p.set (ids::analyze, 0); const auto p = a.p.getResult(); a.run (play (sr, 12, { { 6, 11, 1, 6 } })); check (equal (a.p.getResult(), p), "Pausa no analiza"); a.p.set (ids::analyze, 1);
        Buf z (2, (int) sr * 5); z.clear(); a.run (z); check (a.p.shown (a.p.getResult()).key == 1 && ! a.p.getResult().active, "stop del host: queda el ultimo resultado");
        a.p.set (ids::sensitivity, 50); a.p.set (ids::minBpm, 60); MemoryBlock mb; a.p.getStateInformation (mb); Rig c (sr); c.p.setStateInformation (mb.getData(), (int) mb.getSize()); const auto s = c.p.shown (c.p.getResult());
        check (exactlyEqual (c.p.value (ids::sensitivity), 50.0f) && exactlyEqual (c.p.value (ids::minBpm), 60.0f) && s.key == 1 && s.keySaved && mb.getSize() < 6000, "estado: ajustes y ultimo resultado marcado GUARDADO (" + String (mb.getSize()) + " bytes, sin audio)"); c.run (play (sr, 10, { { 2, 7, 9, 2 } })); check (c.p.shown (c.p.getResult()).key == 2 && ! c.p.shown (c.p.getResult()).keySaved, "lo nuevo reemplaza a lo guardado");
        c.p.setStateInformation ("basura", 6); check (exactlyEqual (c.p.value (ids::sensitivity), 50.0f), "un estado roto se ignora"); c.p.resetAnalysis(); check (c.p.shown (c.p.getResult()).key < 0 && c.p.waitUntilAnalyzed (3000) && c.p.getResult().key() < 0, "Reset borra todo");
        Buf bad = play (sr, 10, { { 0, 5, 7, 0 } }); for (int i = 100; i < bad.getNumSamples(); i += 9973) bad.setSample (i % 2, i, std::numeric_limits<float>::quiet_NaN()); Rig n (sr); n.run (bad); check (n.p.getResult().key() == 0, "NaN sueltos no rompen el analisis: " + show (n.p.getResult()));
    }
}
static void manual()
{
    { Rig r (44100); r.run (play (44100, 10, { { 0, 5, 7, 0 } })); r.p.prepareToPlay (44100, 512); const bool kept = r.p.getResult().key() == 0; r.p.prepareToPlay (48000, 512); check (kept && r.p.getResult().key() < 0, "re-preparar igual conserva; cambiar la frecuencia empieza de cero"); }
    { Rig r (44100); for (int i = 0; i < 8; ++i) r.p.tap (1000 + i * 500.0 + (i % 2 ? 9 : 0)); auto s = r.p.shown (r.p.getResult()); check (s.tap && std::abs (s.bpm - 120) < 3, "TAP: " + String (s.bpm, 1) + ", marcado manual"); r.p.selectTempo (0); check (! r.p.shown (r.p.getResult()).tap, "TAP se deshace");
      r.run (play (44100, 10, { { 0, 5, 7, 0 } })); const auto q = r.p.getResult(); r.p.selectKey (q.keys[1].key); s = r.p.shown (q); check (s.key == q.keys[1].key && s.keyManual, "elegir otra tonalidad: " + r.p.copyText()); }
}

static void fileTests (const File& dir)
{
    const double sr = 44100; const Buf x = mix (play (sr, 24, { { 9 + 12, 2 + 12, 4 + 12, 9 + 12 }, 60.0 / 95 * 4 }), drums (sr, 24, 95, { "kx...x...x...x...", "s...x..x....x..x.", "hx.x.x.x.x.x.x.x." })); const File tmp = dir.getChildFile ("tmp_audio"); tmp.deleteRecursively(); tmp.createDirectory();
    auto write = [&] (AudioFormat& f, const String& name, int channels, double rate = 44100) { const File o = tmp.getChildFile (name); std::unique_ptr<OutputStream> os = std::make_unique<FileOutputStream> (o); if (auto w = f.createWriterFor (os, AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (channels).withBitsPerSample (16))) w->writeFromAudioSampleBuffer (x, 0, x.getNumSamples()); return o; };
    WavAudioFormat wav; AiffAudioFormat aif; FlacAudioFormat flac; std::vector<File> all { write (wav, "a.wav", 2), write (wav, "mono.wav", 1), write (aif, "a.aiff", 2), write (flac, "a.flac", 2) };
    for (const char* e : { "a.mp3", "a.ogg" }) { ChildProcess c; const File o = tmp.getChildFile (e); if (c.start (StringArray { "ffmpeg", "-v", "error", "-y", "-i", all[0].getFullPathName(), o.getFullPathName() })) c.waitForProcessToFinish (20000); if (o.getSize() > 0) all.push_back (o); }
    auto wait = [] (QmeeProcessor& p) { for (int i = 0; i < 6000 && p.fileState() == FileState::running; ++i) Thread::sleep (10); }; Rig r (sr);
    for (const auto& f : all) { MemoryBlock before, after; f.loadFileAsData (before); const double t = Time::getMillisecondCounterHiRes(); r.p.analyzeFile (f); wait (r.p); const auto q = r.p.getResult(); check (r.p.fileState() == FileState::done && q.key() == 21 && std::abs (q.bpm() - 95) < 0.3 && f.loadFileAsData (after) && after == before, f.getFileName() + " en " + String (Time::getMillisecondCounterHiRes() - t, 1) + " ms, sin tocar el archivo: " + show (q) + (r.p.fileState() == FileState::failed ? r.p.fileMessage() : String())); }
    { const Buf n = noise (sr, 0.5); check (identical (r.run (n), n) && r.p.getResult().key() == 21, "en FILE el mixer pasa igual y no pisa el resultado"); r.p.set (ids::tempoPref, 2); Thread::sleep (400); check (std::abs (r.p.getResult().bpm() - 190) < 0.6, "cambiar ajustes recalcula el archivo: " + String (r.p.getResult().bpm(), 1)); r.p.set (ids::tempoPref, 0); Thread::sleep (300); }
    { const auto v = JSON::parse (r.p.exportText (true)); check (v["key"].toString() == "A minor" && v["camelot"].toString() == "8A" && std::abs ((double) v["bpm"] - 95) < 0.3 && v["chords"].size() > 5, "exportar JSON: " + String (v["chords"].size()) + " acordes"); check (r.p.exportText (false).contains ("key,A minor"), "exportar CSV"); info (r.p.copyText()); }
    { const File b = tmp.getChildFile ("roto.wav"); b.replaceWithText ("esto no es audio"); r.p.analyzeFile (b); wait (r.p); check (r.p.fileState() == FileState::failed && r.p.getResult().key() < 0, "archivo roto: " + r.p.fileMessage()); r.p.analyzeFile (tmp.getChildFile ("nada.wav")); wait (r.p); check (r.p.fileState() == FileState::failed, "archivo inexistente: " + r.p.fileMessage()); }
    { const File big = tmp.getChildFile ("largo.wav"); { std::unique_ptr<OutputStream> os = std::make_unique<FileOutputStream> (big); auto w = wav.createWriterFor (os, AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (16)); for (int i = 0; i < 25; ++i) w->writeFromAudioSampleBuffer (x, 0, x.getNumSamples()); }
      r.p.analyzeFile (big); Thread::sleep (60); const bool was = r.p.fileState() == FileState::running; const double t = Time::getMillisecondCounterHiRes(); r.p.cancelFile(); check (was && r.p.fileState() == FileState::cancelled, "cancelar a mitad: " + String (Time::getMillisecondCounterHiRes() - t, 1) + " ms");
      const double u = Time::getMillisecondCounterHiRes(); r.p.analyzeFile (big); wait (r.p); check (r.p.fileState() == FileState::done && r.p.getResult().key() == 21, "archivo de 10 minutos: " + String ((Time::getMillisecondCounterHiRes() - u) / 1000, 1) + " s, " + show (r.p.getResult())); }
    { Rig d (sr); d.p.analyzeFile (tmp.getChildFile ("largo.wav")); Thread::sleep (30); } check (true, "cerrar el plugin mientras analiza no se cuelga"); r.p.analyzeFile (tmp.getChildFile ("nada.wav")); wait (r.p); tmp.deleteRecursively();
}

static void ui (const File& dir)
{
    const double sr = 44100; Rig r (sr); std::unique_ptr<AudioProcessorEditor> ed (r.p.createEditor()); auto& c = dynamic_cast<QmeeEditor*> (ed.get())->canvas;
    auto shot = [&] (const char* name) { const File f = dir.getChildFile (name); f.deleteFile(); FileOutputStream s (f); check (s.openedOk() && PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f), s), String ("captura ") + name); };
    auto go = [&] (double s) { for (double t = 0; t < s; t += 0.0833) c.refresh (0.0833); }; go (0.5); shot ("ui_vacio.png");
    const auto x = mix (play (sr, 16, { { 9 + 12, 2 + 12, 4 + 12, 9 + 12 }, 60.0 / 142 * 4, 0, true, 0.07f }), drums (sr, 16, 142, { "kx.....x...x.....", "s........x.......", "hx.x.x.x.x.x.xxxx" }), 0.7f); r.run (x); r.p.hostBpm = 140; r.p.hostNum = r.p.hostDen = 4; c.refresh (0.0833); check (c.mascot.mood() == Mood::bothFound, "mascota festeja al encontrar key y tempo"); go (0.4); shot ("ui_detectado.png");
    go (3); c.clickKey (1); c.clickTempo (1); go (0.2); shot ("ui_alternativa.png"); check (r.p.shown (r.p.getResult()).keyManual && r.p.shown (r.p.getResult()).tempoManual, "clic en las alternativas las elige"); c.clickKey (0); c.clickTempo (0); check (! r.p.shown (r.p.getResult()).keyManual, "clic en la primera vuelve a lo detectado");
    c.openSettings (true); shot ("ui_ajustes.png"); c.openSettings (false); ed->setSize (760, 480); go (0.2); shot ("ui_min.png"); check (c.compact, "ventana chica: modo compacto"); c.openSettings (true); shot ("ui_min_ajustes.png"); c.openSettings (false); ed->setSize (1200, 680);
    r.p.set (ids::performance, 1); r.p.set (ids::showChroma, 0); go (0.3); check (c.mascot.mood() == Mood::idle && c.mascot.frame() == 0, "Performance: imagen quieta"); shot ("ui_performance.png"); r.p.set (ids::performance, 0); r.p.set (ids::showChroma, 1); r.p.set (ids::mascot, 0); go (0.3); shot ("ui_sin_pibes.png"); r.p.set (ids::mascot, 1);
    r.p.selectKey (-1); r.run (play (sr, 14, { { 10 + 12, 3 + 12, 5 + 12, 10 + 12 } })); go (5); shot ("ui_bemol.png"); r.p.analyzeFile (dir.getChildFile ("no_existe.wav")); Thread::sleep (300); go (0.4); check (c.mascot.mood() == Mood::error, "error de archivo: mascota y aviso"); shot ("ui_error.png");
    { MascotLogic m; MascotLogic::Input in; auto step = [&] (double s) { for (double t = 0; t < s; t += 0.083) m.update (0.083, in); }; step (1); bool ok = m.mood() == Mood::noSignal; in.signal = true; step (1); ok = ok && m.mood() == Mood::listening; in.key = 3; step (0.1); ok = ok && m.mood() == Mood::keyFound; in.key = 4; step (1.2); ok = ok && m.mood() != Mood::keyChange; step (4); in.key = 5; step (0.1); ok = ok && m.mood() == Mood::keyChange; step (1.2); m.trigger (Mood::click); step (0.1); ok = ok && m.mood() == Mood::click; step (1.2); in.clip = true; step (0.1); ok = ok && m.mood() == Mood::clipping; in.clip = false; in.frozen = true; step (1.2); ok = ok && m.mood() == Mood::paused; check (ok, "mascota: estados, espera de 4 s entre festejos, clic, saturacion y pausa"); }
    { const double t = Time::getMillisecondCounterHiRes(); for (int i = 0; i < 20; ++i) ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f); info ("dibujar la ventana entera: " + String ((Time::getMillisecondCounterHiRes() - t) / 20, 1) + " ms"); }
}

static void vst3 (const String& path)
{
    VST3PluginFormat format; OwnedArray<PluginDescription> found; format.findAllTypesForFile (found, path); check (found.size() == 1 && found[0]->name == "QUE MIERDA ESTOY ESCUCHANDO" && found[0]->version == "0.1.0", "el host encuentra el VST3 QUE MIERDA ESTOY ESCUCHANDO 0.1.0"); if (found.isEmpty()) return;
    String error; auto inst = format.createInstanceFromDescription (*found[0], 44100, 256, error); check (inst != nullptr, "el VST3 se instancia " + error); if (inst == nullptr) return;
    auto param = [&] (const String& n) -> AudioProcessorParameter* { for (auto* q : inst->getParameters()) if (q->getName (64) == n) return q; check (false, "falta el parametro " + n); return inst->getParameters()[0]; };
    inst->setRateAndBufferSizeDetails (44100, 256); inst->prepareToPlay (44100, 256); check (inst->getLatencySamples() == 0, "VST3 real: informa 0 muestras de latencia"); const Buf x = mix (play (44100, 8, { { 9 + 12, 2 + 12, 4 + 12, 9 + 12 } }), drums (44100, 8, 142, { "kx.....x...x.....", "s........x.......", "hx.x.x.x.x.x.xxxx" })); Buf y (x); MidiBuffer midi;
    for (int i = 0; i + 256 <= y.getNumSamples(); i += 256) { float* ch[2] { y.getWritePointer (0, i), y.getWritePointer (1, i) }; Buf v (ch, 2, 256); inst->processBlock (v, midi); if (i % 25600 == 0) Thread::sleep (10); } check (identical (x, y), "VST3 real: audio bit a bit igual");
    Thread::sleep (600); param ("Sensitivity")->setValueNotifyingHost (0.4f); MemoryBlock mb; inst->getStateInformation (mb); param ("Sensitivity")->setValueNotifyingHost (0.9f); inst->setStateInformation (mb.getData(), (int) mb.getSize()); check (std::abs (param ("Sensitivity")->getValue() - 0.4f) < 0.01f, "VST3 real: guarda y carga estado");
    // El estado incluye el ultimo resultado: sirve para comprobar que el analisis corre dentro del VST3.
    auto contains = [] (const MemoryBlock& m, const char* what) { const size_t n = std::strlen (what); for (size_t i = 0; i + n <= m.getSize(); ++i) if (std::memcmp (static_cast<const char*> (m.getData()) + i, what, n) == 0) return true; return false; };
    MemoryBlock inner; if (auto xml = AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize())) if (auto* e = xml->getChildByName ("IComponent")) inner.fromBase64Encoding (e->getAllSubText().trim());
    check (contains (inner, "savedKey=\"21\""), "VST3 real: detecto A minor adentro del host");
    std::unique_ptr<AudioProcessorEditor> ed (inst->createEditorIfNeeded()); check (ed != nullptr && ed->getWidth() > 0, "VST3 real: abre su interfaz" + (ed ? " de " + String (ed->getWidth()) + "x" + String (ed->getHeight()) : String()));
}

static void cpu()
{
    const double sr = 44100; const auto x = mix (play (sr, 40, { { 9 + 12, 5, 0, 7 } }), drums (sr, 40, 142, { "kx.....x...x.....", "s........x.......", "hx.x.x.x.x.x.xxxx" })); QmeeProcessor p; p.setRateAndBufferSizeDetails (sr, 256); p.prepareToPlay (sr, 256); MidiBuffer m; double worst = 0, sum = 0; int n = 0; Buf y (x);
    for (int i = 0; i + 256 <= y.getNumSamples(); i += 256) { float* ch[2] { y.getWritePointer (0, i), y.getWritePointer (1, i) }; Buf v (ch, 2, 256); const double t = Time::getMillisecondCounterHiRes(); p.processBlock (v, m); const double d = Time::getMillisecondCounterHiRes() - t; worst = jmax (worst, d); sum += d; if (++n % 200 == 0) p.waitUntilAnalyzed (20000); }
    check (sum / n / 5.805 < 0.002, "hilo de audio, buffer 256: " + String (sum / n / 5.805 * 100, 3) + " % (peor bloque " + String (worst, 3) + " de 5.8 ms)");
    for (float h : { 12.0f, 30.0f }) { AnalyzerSettings s; s.history = h; const double t = Time::getMillisecondCounterHiRes(); analyse (x, sr, s); const double pc = (Time::getMillisecondCounterHiRes() - t) / 400.0; check (pc < 5, "analisis en segundo plano, History " + String (h, 0) + " s: " + String (pc, 2) + " % de un nucleo"); }
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui; const String g (argc > 1 ? argv[1] : ""); const File dir (argc > 2 ? String (argv[2]) : File::getCurrentWorkingDirectory().getFullPathName());
    if (g == "audio") audio(); else if (g == "key44") key24 (44100); else if (g == "key48") key24 (48000); else if (g == "loops1") keyLoops (0); else if (g == "loops2") keyLoops (6); else if (g == "key") keyMore(); else if (g == "tempo44") clicks (44100); else if (g == "tempo48") clicks (48000); else if (g == "tempo") rhythms(); else if (g == "robusto44") robust (44100); else if (g == "robusto48") robust (48000); else if (g == "manual") manual(); else if (g == "file") fileTests (dir); else if (g == "ui") ui (dir); else if (g == "vst3" && argc > 3) vst3 (argv[3]); else if (g == "cpu") cpu(); else check (false, "grupo desconocido");
    std::cout << (failures == 0 ? "TODO OK" : "FALLAS: " + String (failures)) << std::endl; return failures;
}
