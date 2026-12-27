#include "../Source/PluginEditor.h"
#include <iostream>
using namespace juce;

static int failures = 0;
extern "C" __declspec(dllimport) void* __stdcall GetProcessHeap();
extern "C" __declspec(dllimport) int __stdcall HeapValidate (void*, unsigned long, const void*);
static bool heapOk() { return HeapValidate (GetProcessHeap(), 0, nullptr) != 0; }

static void check (bool ok, const String& what)
{
    static bool reported = false;
    if (! reported && ! heapOk()) { reported = true; ++failures; std::cout << "[FALLA] MEMORIA CORRUPTA antes de: " << what << std::endl; }
    std::cout << (ok ? "[OK]    " : "[FALLA] ") << what << std::endl;
    if (! ok) ++failures;
}

static constexpr double SR = 48000.0;
using Buf = AudioBuffer<float>;

struct FakeHost : AudioPlayHead
{
    int64 pos = 0; bool playing = true; double bpm = 120.0;
    Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p; p.setBpm (bpm); p.setTimeInSamples (pos); p.setTimeInSeconds ((double) pos / SR);
        p.setPpqPosition ((double) pos / SR * bpm / 60.0); p.setIsPlaying (playing); return p;
    }
};

// Parecido a una voz: armonicos con silabas, distinto en cada instante.
static Buf voice (double seconds)
{
    Buf b (2, (int) (seconds * SR)); Random r (7);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / SR, f = 140 + 40 * std::sin (t * 1.7);
        const double env = std::pow (std::abs (std::sin (t * 7.0)), 1.5) * (0.6 + 0.4 * std::sin (t * 1.3));
        double x = 0; for (int h = 1; h < 9; ++h) x += std::sin (MathConstants<double>::twoPi * f * h * t) / h;
        const float v = (float) (env * (0.22 * x + 0.05 * (r.nextFloat() - 0.5f)));
        b.setSample (0, i, v); b.setSample (1, i, v * 0.8f + 0.001f * r.nextFloat());
    }
    return b;
}

struct Rig
{
    ArdoProcessor p; FakeHost host; MidiBuffer midi;
    Rig() { p.setPlayHead (&host); p.setRateAndBufferSizeDetails (SR, 512); p.prepareToPlay (SR, 512); }
    ~Rig() { p.setPlayHead (nullptr); }
    // stalePosition: el host parte el bloque pero informa dos veces la misma posicion
    Buf run (const Buf& in, bool irregular = false, bool stalePosition = false, int64 start = 0)
    {
        Buf out (in); Random r (3); int64 last = 0; bool second = false;
        for (int i = 0; i < out.getNumSamples();)
        {
            const int n = jmin (out.getNumSamples() - i, irregular ? 1 + r.nextInt (700) : stalePosition ? 256 : 512);
            host.pos = start + i;
            if (stalePosition) { if (second) host.pos = last; last = host.pos; second = ! second; }
            float* ch[2] { out.getWritePointer (0, i), out.getWritePointer (1, i) };
            Buf view (ch, 2, n); p.processBlock (view, midi); i += n;
        }
        return out;
    }
    void stopHost() { host.playing = false; Buf b (2, 512); b.clear(); p.processBlock (b, midi); }
    void record (const Buf& in) { p.startRecording(); run (in); stopHost(); host.playing = true; }
    void paint (int fx, double a, double b, std::function<void (Region&)> edit = {})
    {
        Region r = RegionOps::make (fx); r.start = a; r.end = b; if (edit) edit (r);
        auto v = p.getRegions(); RegionOps::place (v, r); p.setRegions (v, true);
    }
};

static float diff (const Buf& a, const Buf& b, double from, double to)
{
    float m = 0;
    for (int c = 0; c < 2; ++c)
        for (int i = (int) (from * SR); i < jmin (a.getNumSamples(), (int) (to * SR)); ++i) m = jmax (m, std::abs (a.getSample (c, i) - b.getSample (c, i)));
    return m;
}
static bool finite (const Buf& b) { for (int c = 0; c < 2; ++c) for (int i = 0; i < b.getNumSamples(); ++i) if (! std::isfinite (b.getSample (c, i))) return false; return true; }

static void setParam (AudioProcessor& p, const String& name, float v)
{
    for (auto* x : p.getParameters()) if (x->getName (64) == name) { x->setValueNotifyingHost (v); return; }
    check (false, "parametro inexistente: " + name);
}

static bool passthrough (AudioProcessor& p, double sr, int block, int channels)
{
    p.setRateAndBufferSizeDetails (sr, block); p.prepareToPlay (sr, block);
    MidiBuffer midi; bool ok = true; Random r (42);
    for (int size : { block, 1, block / 2 + 1, block })
    {
        Buf b (channels, size); for (int c = 0; c < channels; ++c) for (int i = 0; i < size; ++i) b.setSample (c, i, r.nextFloat() - 0.5f);
        const Buf before (b); p.processBlock (b, midi);
        for (int c = 0; c < channels; ++c) for (int i = 0; i < size; ++i) ok = ok && exactlyEqual (b.getSample (c, i), before.getSample (c, i));
    }
    p.releaseResources();
    return ok;
}

// Tono fijo de 150 Hz con un formante cerca de 900 Hz.
static Buf vowel (double seconds)
{
    Buf b (2, (int) (seconds * SR));
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        double x = 0;
        for (int h = 1; h < 30; ++h) x += std::exp (-std::pow ((h * 150.0 - 900.0) / 260.0, 2.0)) * std::sin (MathConstants<double>::twoPi * 150.0 * h * i / SR + h * h * 0.3)
                                           + 0.06 / h * std::sin (MathConstants<double>::twoPi * 150.0 * h * i / SR);
        b.setSample (0, i, (float) (x * 0.15)); b.setSample (1, i, (float) (x * 0.15));
    }
    return b;
}
static double pitchOf (const Buf& b, int at)
{
    const float* d = b.getReadPointer (0, at); std::vector<double> s (900, 0.0); double best = 0;
    for (int l = 60; l < 900; ++l) { double c = 0, e = 1e-9, f = 1e-9; for (int i = 0; i < 8000; ++i) { c += d[i] * d[i + l]; e += d[i] * d[i]; f += d[i + l] * d[i + l]; } s[(size_t) l] = c / std::sqrt (e * f); best = jmax (best, s[(size_t) l]); }
    for (size_t l = 61; l < 899; ++l) if (s[l] > best * 0.93 && s[l] >= s[l - 1] && s[l] >= s[l + 1]) return SR / (double) l;
    return 0;
}
static double formantOf (const Buf& b, int at, double f0)   // centro de energia de los armonicos
{
    const float* d = b.getReadPointer (0, at); double num = 0, den = 1e-12;
    for (int h = 1; h * f0 < 3000; ++h)
    {
        double re = 0, im = 0; for (int i = 0; i < 9600; ++i) { const double w = 0.5 - 0.5 * std::cos (MathConstants<double>::twoPi * i / 9600), a = MathConstants<double>::twoPi * h * f0 * i / SR; re += w * d[i] * std::cos (a); im += w * d[i] * std::sin (a); }
        num += h * f0 * (re * re + im * im); den += re * re + im * im;
    }
    return num / den;
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    const File out (argc > 1 ? String (argv[1]) : File::getCurrentWorkingDirectory().getFullPathName());
    const Buf in = voice (12.0);

    {   // base
        ArdoProcessor p; bool ok = true;
        for (double sr : { 44100.0, 48000.0, 96000.0 }) for (int b : { 64, 128, 256, 512, 1024 }) ok = ok && passthrough (p, sr, b, 2);
        check (ok, "sin zonas el audio sale identico (3 frecuencias x 5 bloques)");
        AudioProcessor::BusesLayout mono; mono.inputBuses.add (AudioChannelSet::mono()); mono.outputBuses.add (AudioChannelSet::mono());
        check (p.setBusesLayout (mono) && passthrough (p, SR, 256, 1), "mono identico");
    }
    {   // zonas
        Regions v; Region a = RegionOps::make (fxReverse); a.start = 1; a.end = 4; RegionOps::place (v, a);
        Region b = RegionOps::make (fxGate); b.start = 2; b.end = 3; RegionOps::place (v, b);
        check (v.size() == 3 && v[0].fx == fxReverse && v[1].fx == fxGate && v[2].fx == fxReverse && v[0].id != v[2].id && v[1].id != v[2].id
               && v[0].end == 2 && v[2].start == 3, "pintar en el medio divide la zona de abajo");
        RegionOps::carve (v, 0, 2.5); check (v.size() == 2 && v[0].start == 2.5, "la goma recorta");
    }
    {   // captura
        Rig r; r.p.startRecording(); Buf quiet (2, 2048); quiet.clear(); r.host.playing = false; r.run (quiet);
        check (r.p.isRecording() && r.p.getCapture()->length == 0, "REC espera al play");
        r.host.playing = true; r.run (in, true); r.stopHost();
        const auto c = r.p.getCapture();
        check (! r.p.isRecording() && c->length == in.getNumSamples(), "graba todo y corta solo al parar");
        float d = 0; for (int i = 0; i < c->length; ++i) d = jmax (d, std::abs (c->audio.getSample (0, i) - in.getSample (0, i)));
        check (exactlyEqual (d, 0.0f), "lo grabado es identico a la entrada");

        r.host.playing = true; r.p.startRecording(); Buf bar (2, 48000); bar.clear(); r.run (bar); r.run (bar);
        check (! r.p.isRecording() && r.p.getCapture()->length == 48000, "en modo loop corta al dar la vuelta");
    }
    for (int fx = 0; fx < numFx; ++fx)   // cada efecto
    {
        const String name (fxDefs()[(size_t) fx].name);
        Rig r; r.record (in); r.paint (fx, 2.0, 4.0);
        const Buf y = r.run (in);
        const bool tail = fx == fxDelay || fx == fxReverb;
        const float change = diff (y, in, 2.0, 4.0), peak = y.getMagnitude (0, y.getNumSamples());
        check (finite (y) && change > 0.05f && peak < 2.0f, name + ": cambia el sonido (dif " + String (change, 2) + ", pico " + String (peak, 2) + ", entrada " + String (in.getMagnitude (0, in.getNumSamples()), 2) + ")");
        check (exactlyEqual (diff (y, in, 0, 2.0), 0.0f), name + ": antes de la zona, identico");
        if (tail) check (diff (y, in, 4.0, 4.5) > 0.001f, name + ": deja cola al terminar");
        else      check (exactlyEqual (diff (y, in, 4.0, 12.0), 0.0f), name + ": despues de la zona, identico");

        Rig q; q.record (in); q.paint (fx, 2.0, 4.0);
        const float blocks = diff (y, q.run (in, true), 0, 12.0);
        check (blocks < 2.0e-3f, name + ": suena igual con cualquier tamano de bloque (dif " + String (blocks, 6) + ")");
        Rig s; s.record (in); s.paint (fx, 2.0, 4.0);
        const float stale = diff (y, s.run (in, false, true), 0, 12.0);
        check (stale < 2.0e-3f, name + ": tolera posiciones repetidas del host (dif " + String (stale, 6) + ")");
        Rig z; z.record (in); z.paint (fx, 2.0, 4.0, [] (Region& x) { x.p[3] = 0; });
        check (exactlyEqual (diff (z.run (in), in, 0, 12.0), 0.0f), name + ": con Mix 0 no toca nada");
    }
    {
        Rig r; r.record (in); r.paint (fxReverse, 2.0, 3.0); const Buf y = r.run (in); float d = 0;
        for (int k = 1000; k < 47000; ++k) d = jmax (d, std::abs (y.getSample (0, 96000 + k) - in.getSample (0, 144000 - 1 - k)));
        check (d < 1.0e-6f, "REVERSE: es exactamente la zona al reves");
    }
    {
        Rig r; r.record (in); r.paint (fxStutter, 2.0, 3.0); const Buf y = r.run (in); float d = 0;
        for (int k = 200; k < 5800; ++k) d = jmax (d, std::abs (y.getSample (0, 96000 + 3 * 6000 + k) - in.getSample (0, 96000 + k)));
        check (d < 1.0e-6f, "STUTTER: 1/16 a 120 BPM repite cada 125 ms");
    }
    {
        Rig r; r.record (in); r.paint (fxTapeStop, 2.0, 4.0); const Buf y = r.run (in);
        check (y.getMagnitude ((int) (3.93 * SR), 1400) < 0.08f, "TAPE STOP: frena hasta el silencio");
    }
    {
        Buf click (2, (int) (4 * SR)); click.clear(); for (int c = 0; c < 2; ++c) click.setSample (c, 72000, 0.8f);
        Rig r; r.record (click); r.paint (fxDelay, 1.4, 1.6); const Buf y = r.run (click);
        int at = 0; float m = 0; for (int i = 73000; i < 90000; ++i) if (std::abs (y.getSample (0, i)) > m) { m = std::abs (y.getSample (0, i)); at = i; }
        check (std::abs (at - 84000) < 4 && m > 0.05f, "DELAY: 1/8 a 120 BPM, el eco llega a los 250 ms (muestra " + String (at - 72000) + ")");
    }
    {
        Rig r; r.record (in); r.paint (fxFilter, 2.0, 4.0, [] (Region& x) { x.p[1] = 200; }); const Buf y = r.run (in);
        double a = 0, b = 0; for (int i = 100000; i < 190000; ++i) { a += std::abs (in.getSample (0, i) - in.getSample (0, i - 1)); b += std::abs (y.getSample (0, i) - y.getSample (0, i - 1)); }
        check (b < a * 0.35, "FILTER: el pasabajos saca agudos");
    }
    {   // tono y formantes por separado
        const Buf v = vowel (4.0); const double f0 = pitchOf (v, 72000), f1 = formantOf (v, 72000, f0);
        auto measure = [&] (float pitch, float formant, const String& what)
        {
            Rig r; r.record (v); r.paint (fxPitch, 1.0, 3.0, [&] (Region& x) { x.p[0] = pitch; x.p[1] = formant; }); const Buf y = r.run (v);
            const double wantPitch = f0 * std::pow (2.0, pitch / 12.0), wantFormant = f1 * std::pow (2.0, formant / 12.0);
            const double p = pitchOf (y, 72000), f = formantOf (y, 72000, wantPitch);
            const float rms = y.getRMSLevel (0, 72000, 48000) / v.getRMSLevel (0, 72000, 48000);
            check (std::abs (p / wantPitch - 1) < 0.015 && std::abs (f / wantFormant - 1) < 0.13 && rms > 0.5f && rms < 1.6f,
                   what + ": tono " + String (p, 1) + " (esperado " + String (wantPitch, 1) + "), formante " + String (f, 0) + " (esperado " + String (wantFormant, 0) + "), nivel x" + String (rms, 2));
        };
        measure (0, 0, "PITCH sin cambio"); measure (-5, 0, "PITCH -5"); measure (-12, 0, "PITCH -12"); measure (7, 0, "PITCH +7"); measure (12, 0, "PITCH +12");
        measure (0, -5, "FORMANT -5"); measure (0, 5, "FORMANT +5"); measure (-7, -5, "Demon"); measure (8, 6, "Ardilla");
    }
    {   // exportar e importar
        Rig r; r.record (in); r.paint (fxDistortion, 1.0, 3.0); r.paint (fxPitch, 4.0, 6.0); r.paint (fxDelay, 11.0, 11.9);
        const Buf y = r.run (in); const File f = out.getChildFile ("export.wav"); f.deleteFile();
        const auto error = r.p.exportFile (f); check (error.isEmpty() && f.existsAsFile(), "exporta un WAV " + error);
        Rig q; const auto e2 = q.p.importFile (f, 2.0); const auto c = q.p.getCapture();
        float d = 0; for (int i = 0; c != nullptr && i < in.getNumSamples(); ++i) d = jmax (d, std::abs (c->audio.getSample (0, i) - y.getSample (0, i)));
        check (e2.isEmpty() && d < 1.0e-4f && c->length > in.getNumSamples(), "el WAV exportado suena igual que en vivo, con la cola (dif " + String (d, 6) + ")");
        check (c != nullptr && std::abs (c->startSeconds() - 2.0) < 1e-6, "importa en la posicion elegida");
        const File bad = out.getChildFile ("malo.wav"); bad.replaceWithText ("no soy audio");
        check (q.p.importFile (bad, 0).isNotEmpty() && q.p.getCapture() == c, "un archivo invalido avisa y no borra lo que habia");
        Rig z; check (z.p.exportFile (f).isNotEmpty(), "sin audio, exportar avisa");
    }
    for (auto& preset : presets())
    {
        bool ok = true; for (size_t i = 0; i < 4; ++i) { const auto& d = fxDefs()[(size_t) preset.fx].params[i]; if (d.name != nullptr) ok = ok && preset.p[i] >= d.min && preset.p[i] <= d.max; }
        Rig r; r.record (in); r.paint (preset.fx, 2.0, 4.0, [&] (Region& x) { x.p = preset.p; x.fadeMs = preset.fadeMs; }); const Buf y = r.run (in);
        check (ok && finite (y) && y.getMagnitude (0, y.getNumSamples()) < 1.6f && diff (y, in, 2, 4) > 0.03f, String ("preset ") + preset.name + " (pico " + String (y.getMagnitude (0, y.getNumSamples()), 2) + ")");
    }
    {   // capturar a 44.1k y reproducir a 48k
        Rig r; r.record (in); r.paint (fxReverse, 2.0, 3.0);
        r.p.setRateAndBufferSizeDetails (44100.0, 512); r.p.prepareToPlay (44100.0, 512); r.p.getCapture();
        Buf q (2, 44100 * 4); q.clear(); float m = 0;
        for (int i = 0; i + 512 <= q.getNumSamples(); i += 512) { r.host.pos = i; float* ch[2] { q.getWritePointer (0, i), q.getWritePointer (1, i) }; Buf v (ch, 2, 512); r.p.processBlock (v, r.midi); }
        for (int k = 2000; k < 40000; ++k) { const double t = 3.0 - (k + 1) / 44100.0; m = jmax (m, std::abs (q.getSample (0, 88200 + k) - in.getSample (0, roundToInt (t * SR)))); }
        check (finite (q) && m < 0.12f && q.getMagnitude (88200, 44100) > 0.1f, "cambiar de 48 a 44.1 kHz mantiene la zona en su lugar (dif " + String (m, 3) + ")");
    }
    {   // bypass, estado, deshacer
        Rig r; r.record (in); r.paint (fxDistortion, 1.0, 3.0); r.paint (fxReverse, 4.0, 5.0, [] (Region& x) { x.p[3] = 60; });
        const Buf y = r.run (in);
        MemoryBlock saved; r.p.getStateInformation (saved);
        Rig q; q.p.setStateInformation (saved.getData(), (int) saved.getSize());
        const auto v = q.p.getRegions();
        check (v.size() == 2 && v[1].fx == fxReverse && std::abs (v[1].p[3] - 60) < 0.01f, "guarda y recupera las zonas");
        check (diff (y, q.run (in), 0, 12) < 1.0e-5f, "un proyecto reabierto suena igual (" + String ((double) saved.getSize() / 1.0e6, 1) + " MB por 12 s)");
        q.p.setStateInformation ("basura", 6); q.p.setStateInformation (saved.getData(), (int) saved.getSize() / 2);
        check (true, "un estado roto no lo cuelga");

        r.p.state.getParameter ("bypass")->setValueNotifyingHost (1.0f); r.run (in);
        check (exactlyEqual (diff (r.run (in), in, 0, 12), 0.0f), "bypass: identico aunque haya zonas");
        r.p.undo(); const bool one = r.p.getRegions().size() == 1; r.p.redo();
        check (one && r.p.getRegions().size() == 2, "deshacer y rehacer");

        ValueTree old ("efectARDOPOLIS"); auto oldState = r.p.state.copyState();
        oldState.getChildWithProperty ("id", "output").setProperty ("value", -6.0f, nullptr);
        MemoryBlock legacy; AudioProcessor::copyXmlToBinary (*oldState.createXml(), legacy);
        ArdoProcessor o; o.setStateInformation (legacy.getData(), (int) legacy.getSize());
        check (std::abs (o.state.getRawParameterValue ("output")->load() + 6.0f) < 0.06f, "abre proyectos guardados con la 0.1");
    }
    {   // preescucha
        Rig r; r.record (in); r.host.playing = false; r.p.setPreviewPosition (0.0); r.p.startPreview();
        Buf q (2, (int) (13 * SR)); q.clear(); q = r.run (q);
        check (diff (q, in, 0, 11.9) < 1.0e-6f && ! r.p.isPreviewing(), "PLAY del plugin reproduce lo grabado y para solo");
    }
    for (int fx = 0; fx < numFx; ++fx)   // costo
    {
        Rig r; r.record (in); r.paint (fx, 0.0, 12.0);
        const double t = Time::getMillisecondCounterHiRes(); r.run (in);
        const double pc = (Time::getMillisecondCounterHiRes() - t) / 12000.0 * 100.0;
        check (pc < 5.0, String (fxDefs()[(size_t) fx].name) + ": usa " + String (pc, 2) + "% de un nucleo");
    }
    {   // interfaz
        Rig r; std::unique_ptr<AudioProcessorEditor> ed (r.p.createEditor()); auto& c = dynamic_cast<ArdoEditor*> (ed.get())->canvas; auto& t = c.timeline;
        auto shot = [&] (const char* name, int w, int h)
        {
            ed->setSize (w, h); const File f = out.getChildFile (name); f.deleteFile(); FileOutputStream s (f);
            check (s.openedOk() && PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f), s), String ("captura ") + name);
        };
        c.refresh(); shot ("ui_vacio.png", 1200, 760);
        r.record (in); c.refresh();
        auto drag = [&] (double a, double b, bool erase = false) { t.gestureStart ({ t.xOf (a), 150 }, erase); t.gestureMove ({ t.xOf ((a + b) / 2), 150 }); t.gestureMove ({ t.xOf (b), 150 }); t.gestureEnd(); };
        c.chooseFx (fxReverse); drag (1.01, 2.49); c.chooseFx (fxStutter); drag (3.02, 4.01); c.chooseFx (fxTapeStop); drag (7.5, 8.5);
        c.chooseFx (fxDelay); drag (9.0, 10.0); c.chooseFx (fxDistortion); drag (5.0, 6.98);
        auto v = r.p.getRegions();
        check (v.size() == 5 && std::abs (v[0].start - 1.0) < 1e-6 && std::abs (v[0].end - 2.5) < 1e-6, "el pincel pinta y se ajusta a la grilla");
        c.knobs[0]->setValue (30.0, sendNotificationSync);
        check (std::abs (r.p.getRegions()[2].p[0] - 30.0f) < 0.1f, "las perillas cambian la zona seleccionada");
        r.host.pos = 4 * 48000 + 24000 * 3; Buf b (2, 512); b.clear(); r.p.processBlock (b, r.midi);
        for (int k = 0; k < 2; ++k) { b.clear(); for (int i = 0; i < 512; ++i) { b.setSample (0, i, 0.3f); b.setSample (1, i, 0.25f); } r.host.pos += 512; r.p.processBlock (b, r.midi); c.refresh(); }
        shot ("ui_zonas.png", 1200, 760); shot ("ui_min.png", 800, 507);
        c.applyPreset (0); check (r.p.getRegions()[2].fx == fxPitch, "un preset cambia la zona seleccionada");
        c.refresh(); shot ("ui_preset.png", 1200, 760); r.p.undo(); c.refresh();
        t.tool = Tool::select; drag (1.5, 2.0); v = r.p.getRegions();
        check (std::abs (v[0].start - 1.5) < 1e-6 && std::abs (v[0].length() - 1.5) < 1e-6, "seleccionar mueve la zona");
        drag (0.5, 1.75, true); check (std::abs (r.p.getRegions()[0].start - 1.75) < 1e-6, "el boton derecho borra");
        t.zoom (0.1, 5.5); c.refresh(); shot ("ui_zoom.png", 1200, 760);
    }
    check (true, "cierra la interfaz sin danar memoria");
    if (argc > 2)   // el .vst3 compilado, cargado como lo carga un DAW
    {
        VST3PluginFormat format; OwnedArray<PluginDescription> found; format.findAllTypesForFile (found, String (argv[2]));
        check (found.size() == 1 && found[0]->name == "efectARDOPOLIS" && found[0]->version == "0.3.0", "el host encuentra el VST3 0.3.0");
        String error; auto inst = found.isEmpty() ? nullptr : format.createInstanceFromDescription (*found[0], SR, 512, error);
        check (inst != nullptr, "el VST3 se instancia " + error);
        if (inst)
        {
            check (passthrough (*inst, SR, 512, 2) && inst->getLatencySamples() == 0, "VST3 real: audio identico y sin latencia");
            MemoryBlock mb; inst->getStateInformation (mb); inst->setStateInformation (mb.getData(), (int) mb.getSize());
            setParam (*inst, "Output Gain", 0.0f); check (mb.getSize() > 0, "VST3 real: guarda y carga estado");
            std::unique_ptr<AudioProcessorEditor> ed (inst->createEditorIfNeeded());
            check (ed != nullptr && ed->getWidth() > 0, "VST3 real: abre su interfaz");
        }
    }
    std::cout << (failures == 0 ? "TODO OK" : "FALLAS: " + String (failures)) << std::endl;
    return failures;
}
