#include "PluginProcessor.h"
#include "UI/PluginEditor.h"
using namespace juce;

static const char* const rawIds[] { ids::source, ids::analyze, ids::hold, ids::history, ids::sensitivity, ids::minBpm, ids::maxBpm, ids::a4 };
static constexpr double maxFileSeconds = 1800;

QmeeProcessor::QmeeProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo()).withOutput ("Output", AudioChannelSet::stereo())),
      state (*this, nullptr, "QMEE", createLayout())
{
    for (size_t i = 0; i < raw.size(); ++i) raw[i] = state.getRawParameterValue (rawIds[i]);
    ringL.resize ((size_t) fifo.getTotalSize()); ringR.resize (ringL.size());
    setLatencySamples (0); worker.startThread (Thread::Priority::low);
}
QmeeProcessor::~QmeeProcessor() { job.signalThreadShouldExit(); worker.signalThreadShouldExit(); worker.notify(); job.stopThread (10000); worker.stopThread (10000); }

bool QmeeProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto o = l.getMainOutputChannelSet();
    return (o == AudioChannelSet::mono() || o == AudioChannelSet::stereo()) && l.getMainInputChannelSet() == o;
}

void QmeeProcessor::prepareToPlay (double sampleRate, int)
{
    const ScopedLock sl (work); fifo.reset(); pending = 0; gap = false;
    if (exactlyEqual (sampleRate, rate) && live != nullptr) return;       // el host puede preparar de nuevo sin cambiar nada: no se pierde el analisis
    rate = sampleRate; live = std::make_unique<Analyzer> (sampleRate, 31.0, false);
    const ScopedLock rl (resultLock); liveResult = {}; liveChords.clear();
}

// El audio no se toca: solo se copia a la cola del analisis.
void QmeeProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    const int n = buffer.getNumSamples(), in = jmin (2, getTotalNumInputChannels(), buffer.getNumChannels());
    for (int c = getTotalNumInputChannels(); c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, n);
    if (auto* ph = getPlayHead()) if (const auto pos = ph->getPosition())
    {
        if (const auto b = pos->getBpm()) hostBpm.store (*b, std::memory_order_relaxed);
        if (const auto t = pos->getTimeSignature()) { hostNum.store (t->numerator, std::memory_order_relaxed); hostDen.store (t->denominator, std::memory_order_relaxed); }
    }
    if (in == 0 || n == 0) return;
    if (fifo.getFreeSpace() < n) { gap = true; overflows.fetch_add (1, std::memory_order_relaxed); return; }
    const float* l = buffer.getReadPointer (0); const float* r = buffer.getReadPointer (in > 1 ? 1 : 0);
    int a, na, b, nb; fifo.prepareToWrite (n, a, na, b, nb);
    FloatVectorOperations::copy (ringL.data() + a, l, na); FloatVectorOperations::copy (ringR.data() + a, r, na);
    if (nb > 0) { FloatVectorOperations::copy (ringL.data() + b, l + na, nb); FloatVectorOperations::copy (ringR.data() + b, r + na, nb); }
    pending.fetch_add (n, std::memory_order_relaxed); fifo.finishedWrite (na + nb);
}

//============================================================================== analisis en vivo
AnalyzerSettings QmeeProcessor::settings() const
{
    AnalyzerSettings s; s.history = raw[3]->load(); s.sensitivity = raw[4]->load(); s.minBpm = raw[5]->load(); s.maxBpm = raw[6]->load(); s.a4 = raw[7]->load();
    s.tempoPref = (int) state.getRawParameterValue (ids::tempoPref)->load(); return s;
}
void QmeeProcessor::Worker::run() { while (! threadShouldExit()) if (! owner.drain()) wait (12); }

bool QmeeProcessor::drain()
{
    const ScopedLock sl (work); if (live == nullptr) return false;
    const auto s = settings(); const bool isFile = raw[0]->load() > 0.5f;
    if (resetFlag.exchange (false)) { live->clear(); publish (live->result(), live->chordLog(), false); }
    if (gap.exchange (false)) live->newSegment();

    int a, na, b, nb; fifo.prepareToRead (jmin (4096, fifo.getNumReady()), a, na, b, nb); const int n = na + nb;
    if (n > 0)
    {
        const bool feed = ! isFile && raw[1]->load() > 0.5f; if (feed && ! wasFeeding) live->newSegment(); wasFeeding = feed; float top = 0;
        for (const auto [at, len] : { std::pair (a, na), std::pair (b, nb) })
        {
            const float* l = ringL.data() + at; const float* r = ringR.data() + at;
            for (int i = 0; i < len; ++i) { const float x = l[i], y = r[i]; if (! std::isfinite (x) || ! std::isfinite (y)) continue; top = jmax (top, std::abs (x), std::abs (y)); meanPower += (0.5f * (x * x + y * y) - meanPower) * (float) (3.0 / rate); }
            if (feed && len > 0) live->push (l, r, len, s);
        }
        fifo.finishedRead (n); rms = std::sqrt (jmax (0.0f, meanPower)); if (top > peak) peak = top;
        if (feed) publish (live->result(), live->chordLog(), false);
        pending.fetch_sub (n);
    }
    else if (fifo.getNumReady() == 0) { meanPower *= 0.95f; rms = std::sqrt (jmax (0.0f, meanPower)); }
    if (isFile && fromFile != nullptr && fileStatus == FileState::done && ! (s == fileSettings)) { fileSettings = s; fromFile->evaluate (s); publish (fromFile->result(), fromFile->chordLog(), true); }
    return n > 0;
}
void QmeeProcessor::publish (const Analysis& r, const std::vector<ChordEvent>& c, bool isFile)
{
    if (! isFile && raw[2]->load() > 0.5f && r.seconds > 0) return;       // Hold congela lo mostrado, el analisis sigue
    const ScopedLock sl (resultLock); (isFile ? fileResult : liveResult) = r; (isFile ? fileChords : liveChords) = c;
}
bool QmeeProcessor::waitUntilAnalyzed (int ms) const { for (; ms > 0 && (pending.load() > 0 || resetFlag); ms -= 2) Thread::sleep (2); return pending.load() == 0; }

//============================================================================== archivo
void QmeeProcessor::analyzeFile (const File& f)
{
    cancelFile(); { const ScopedLock sl (work); fromFile.reset(); } { const ScopedLock rl (resultLock); fileResult = {}; fileChords.clear(); message = f.getFileName(); }
    selKey = -1; selBpm = tapBpm = 0; progress = 0; fileStatus = FileState::running; job.file = f; set (ids::source, 1); job.startThread (Thread::Priority::low);
}
void QmeeProcessor::cancelFile() { job.stopThread (10000); }
void QmeeProcessor::finishFile (FileState s, const String& m) { { const ScopedLock rl (resultLock); if (m.isNotEmpty()) message = m; } fileStatus = s; }
String QmeeProcessor::fileMessage() const { const ScopedLock rl (resultLock); return message; }

void QmeeProcessor::FileJob::run()
{
    AudioFormatManager formats; formats.registerBasicFormats(); std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (file));     // solo lectura
    if (reader == nullptr) { owner.finishFile (FileState::failed, file.existsAsFile() ? "Formato no soportado o archivo roto" : "No encuentro ese archivo"); return; }
    const double sr = reader->sampleRate, secs = (double) reader->lengthInSamples / jmax (1.0, sr);
    if (sr < 8000 || sr > 192000 || reader->lengthInSamples <= 0 || reader->numChannels == 0) { owner.finishFile (FileState::failed, "Archivo vacio o con frecuencia de muestreo rara"); return; }
    if (secs > maxFileSeconds) { owner.finishFile (FileState::failed, "Dura mas de 30 minutos: usa uno mas corto"); return; }
    const auto s = owner.settings(); auto an = std::make_unique<Analyzer> (sr, secs + 1, true); const int channels = jmin (2, (int) reader->numChannels); AudioBuffer<float> b (2, 32768);
    for (int64 at = 0; at < reader->lengthInSamples; at += b.getNumSamples())
    {
        if (threadShouldExit()) { owner.finishFile (FileState::cancelled, {}); return; }
        const int n = (int) jmin ((int64) b.getNumSamples(), reader->lengthInSamples - at); b.clear();
        if (! reader->read (&b, 0, n, at, true, channels > 1)) { owner.finishFile (FileState::failed, "El archivo esta cortado o danado"); return; }
        an->push (b.getReadPointer (0), channels > 1 ? b.getReadPointer (1) : nullptr, n, s); owner.progress = (float) ((double) (at + n) / (double) reader->lengthInSamples) * 0.98f;
    }
    an->evaluate (s); if (threadShouldExit()) { owner.finishFile (FileState::cancelled, {}); return; }
    owner.publish (an->result(), an->chordLog(), true);
    { const ScopedLock sl (owner.work); owner.fromFile = std::move (an); owner.fileSettings = s; }
    owner.progress = 1.0f; owner.finishFile (FileState::done, {});
}

//============================================================================== hilo de mensajes
void QmeeProcessor::set (const char* id, float v) { auto* p = state.getParameter (id); p->beginChangeGesture(); p->setValueNotifyingHost (p->convertTo0to1 (v)); p->endChangeGesture(); }
Analysis QmeeProcessor::getResult() const { const ScopedLock sl (resultLock); return on (ids::source) ? fileResult : liveResult; }

Shown QmeeProcessor::shown (const Analysis& r) const
{
    Shown s; s.key = r.key(); s.bpm = r.bpm();
    if (s.key < 0) if (const int k = state.state.getProperty ("savedKey", -1); isPositiveAndBelow (k, 24)) { s.key = k; s.keySaved = true; }
    if (s.bpm <= 0) if (const double b = state.state.getProperty ("savedBpm", 0.0); b >= 20 && b <= 400) { s.bpm = b; s.tempoSaved = true; }
    if (selKey >= 0) { s.keyManual = selKey != s.key; s.key = selKey; s.keySaved = false; }
    if (tapBpm > 0) { s.bpm = tapBpm; s.tap = s.tempoManual = true; s.tempoSaved = false; }
    else if (selBpm > 0) for (int i = 1; i < r.numTempos; ++i) if (std::abs (r.tempos[(size_t) i].bpm / selBpm - 1) < 0.04) { s.bpm = r.tempos[(size_t) i].bpm; s.tempoManual = true; s.tempoSaved = false; }
    return s;
}
void QmeeProcessor::selectKey (int k) { selKey = k; }
void QmeeProcessor::selectTempo (double b) { selBpm = b; tapBpm = 0; taps.clear(); }
void QmeeProcessor::resetAnalysis()
{
    selKey = -1; selBpm = tapBpm = 0; taps.clear(); state.state.removeProperty ("savedKey", nullptr); state.state.removeProperty ("savedBpm", nullptr);
    if (on (ids::source)) { cancelFile(); { const ScopedLock sl (work); fromFile.reset(); } const ScopedLock rl (resultLock); fileResult = {}; fileChords.clear(); message.clear(); fileStatus = FileState::none; }
    { const ScopedLock rl (resultLock); liveResult = {}; liveChords.clear(); } resetFlag = true; worker.notify();
}
void QmeeProcessor::tap (double now)
{
    if (! taps.empty() && now - taps.back() > 2000.0) taps.clear();
    taps.push_back (now); if (taps.size() > 9) taps.erase (taps.begin()); if (taps.size() < 4) return;
    std::vector<double> d; for (size_t i = 1; i < taps.size(); ++i) d.push_back (taps[i] - taps[i - 1]); std::sort (d.begin(), d.end());
    // promedio de los intervalos parecidos a la mediana: un toque errado no cuenta
    const double mid = d[d.size() / 2]; double sum = 0; int n = 0; for (double x : d) if (std::abs (x / mid - 1) < 0.2) { sum += x; ++n; } const double m = sum / n; if (m > 150) tapBpm = 60000.0 / m;
}

String QmeeProcessor::copyText() const
{
    const auto r = getResult(); const auto s = shown (r); String k = keyName (s.key); if (keySharp (s.key) != k) k << " (" << keySharp (s.key) << ")";
    return "Key: " + k + " | Camelot: " + camelot (s.key) + " | Relative: " + keyName (relativeKey (s.key)) + " | Tempo: " + (s.bpm > 0 ? String (s.bpm, 1) + " BPM" + (s.tap ? " (tap)" : "") : String ("Unknown"));
}
String QmeeProcessor::exportText (bool json) const
{
    const auto r = getResult(); const auto s = shown (r); std::vector<ChordEvent> ch; { const ScopedLock rl (resultLock); ch = on (ids::source) ? fileChords : liveChords; }
    static const char* const levels[] { "unknown", "low", "medium", "high" }; const String from = on (ids::source) ? fileMessage() : String ("live");
    if (json)
    {
        auto* o = new DynamicObject(); const var root (o); o->setProperty ("plugin", String ("QUE MIERDA ESTOY ESCUCHANDO? ") + QMEE_VERSION); o->setProperty ("source", from); o->setProperty ("analyzedSeconds", r.seconds);
        o->setProperty ("key", keyName (s.key)); o->setProperty ("keyManual", s.keyManual); o->setProperty ("keySaved", s.keySaved); o->setProperty ("keyScoreLevel", levels[(int) r.keyLevel]); o->setProperty ("camelot", camelot (s.key)); o->setProperty ("relative", keyName (relativeKey (s.key)));
        Array<var> keys; if (r.keyLevel != Level::unknown) for (const auto& k : r.keys) { auto* e = new DynamicObject(); e->setProperty ("key", keyName (k.key)); e->setProperty ("score", k.score); keys.add (var (e)); } o->setProperty ("keyCandidates", keys);
        o->setProperty ("bpm", s.bpm > 0 ? var (s.bpm) : var()); o->setProperty ("bpmSource", s.tap ? "tap" : s.tempoManual ? "selected" : s.tempoSaved ? "saved" : "detected"); o->setProperty ("tempoScoreLevel", levels[(int) r.tempoLevel]);
        Array<var> ts; if (r.tempoLevel != Level::unknown) for (int i = 0; i < r.numTempos; ++i) { auto* e = new DynamicObject(); e->setProperty ("bpm", r.tempos[(size_t) i].bpm); e->setProperty ("score", r.tempos[(size_t) i].score); ts.add (var (e)); } o->setProperty ("tempoCandidates", ts);
        o->setProperty ("meter", r.meter > 0 ? String (r.meter) + "/4" : String ("unknown")); o->setProperty ("tuningCents", r.tuningKnown ? var (r.tuningCents) : var());
        Array<var> cv; for (float c : r.chroma) cv.add (c); o->setProperty ("chroma", cv);
        Array<var> cs; for (const auto& c : ch) { auto* e = new DynamicObject(); e->setProperty ("time", c.time); e->setProperty ("chord", chordName (c.chord)); cs.add (var (e)); } o->setProperty ("chords", cs);
        return JSON::toString (root);
    }
    String t; t << "field,value\nsource,\"" << from.replace ("\"", "\"\"") << "\"\nkey," << keyName (s.key) << "\nkey_score," << levels[(int) r.keyLevel] << "\ncamelot," << camelot (s.key) << "\nrelative," << keyName (relativeKey (s.key))
                << "\nbpm," << (s.bpm > 0 ? String (s.bpm, 2) : String ("unknown")) << "\ntempo_score," << levels[(int) r.tempoLevel] << "\nmeter," << (r.meter > 0 ? String (r.meter) + "/4" : String ("unknown")) << "\n\nchord_time_s,chord\n";
    for (const auto& c : ch) t << String (c.time, 2) << "," << chordName (c.chord) << "\n";
    return t;
}

// Se guardan los ajustes y el ultimo resultado (marcado como guardado). Nunca audio ni rutas de archivos.
void QmeeProcessor::getStateInformation (MemoryBlock& out)
{
    auto t = state.copyState(); const auto s = shown (getResult()); t.setProperty ("version", 1, nullptr); t.setProperty ("savedKey", s.key, nullptr); t.setProperty ("savedBpm", s.bpm, nullptr);
    if (auto xml = t.createXml()) copyXmlToBinary (*xml, out);
}
void QmeeProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size)) if (xml->hasTagName (state.state.getType())) state.replaceState (ValueTree::fromXml (*xml));
}

AudioProcessorEditor* QmeeProcessor::createEditor() { return new QmeeEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new QmeeProcessor(); }
