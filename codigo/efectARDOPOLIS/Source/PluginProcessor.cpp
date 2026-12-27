#include "PluginProcessor.h"
#include "PluginEditor.h"
using namespace juce;

static AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "output", 1 }, "Output Gain",
        NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f, AudioParameterFloatAttributes().withLabel ("dB")));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass", false));
    return l;
}

ArdoProcessor::ArdoProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo())
                                       .withOutput ("Output", AudioChannelSet::stereo())),
      state (*this, nullptr, "efectARDOPOLIS", makeLayout()),
      pending (std::make_unique<RegionSet>()), live (std::make_unique<RegionSet>())
{
    bypass = dynamic_cast<AudioParameterBool*> (state.getParameter ("bypass"));
    gainDb = state.getRawParameterValue ("output");
}

bool ArdoProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    return out == l.getMainInputChannelSet() && (out == AudioChannelSet::mono() || out == AudioChannelSet::stereo());
}

void ArdoProcessor::prepareToPlay (double sampleRate, int maxBlock)
{
    maxChunk = jmax (32, maxBlock);
    dry.setSize (2, maxChunk);
    engine.prepare (sampleRate, maxChunk);
    gain.reset (sampleRate, 0.02);
    fxAmount.reset (sampleRate, 0.02);
    gain.setCurrentAndTargetValue (bypass->get() ? 1.0f : Decibels::decibelsToGain (gainDb->load()));
    fxAmount.setCurrentAndTargetValue (bypass->get() ? 0.0f : 1.0f);
    lastReported = -1; wasPlaying = false;
    // La captura en curso no sobrevive a un cambio de frecuencia de muestreo.
    if (recording && recordStarted) recording = false;
}

//============================================================================== hilo de audio
void ArdoProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), numCh = jmin (2, buffer.getNumChannels());
    if (n == 0 || numCh == 0) return;
    const double sr = getSampleRate();

    bool playing = false; int64 pos = expected; double bpm = lastBpm;
    if (auto* head = getPlayHead())
        if (const auto info = head->getPosition())
        {
            playing = info->getIsPlaying();
            meters.bpm = info->getBpm().orFallback (0.0);
            if (const auto b = info->getBpm(); b && *b > 1.0) { bpm = *b; lastBpm = bpm; }
            int64 reported = expected; bool has = false;
            if (const auto s = info->getTimeInSamples()) { reported = *s; has = true; }
            else if (const auto t = info->getTimeInSeconds()) { reported = (int64) std::llround (*t * sr); has = true; }
            if (playing && has)
            {
                // Algunos hosts repiten la misma posicion en bloques partidos, o redondean unas muestras.
                const bool stale = wasPlaying && reported == lastReported;
                const bool close = wasPlaying && std::abs (reported - expected) <= 32;
                pos = stale || close ? expected : reported;
            }
            else if (has) pos = reported;
            lastReported = reported;
            if (const auto q = info->getPpqPosition()) meters.beatOffset = *q - (double) reported / sr * bpm / 60.0;
        }
    if (playing)
    {
        previewing = false;
        if (recording && recordStarted && wasPlaying && pos != expected) recording = false;   // loop o salto
    }
    else if (recording && recordStarted) recording = false;                                   // el host paro
    wasPlaying = playing;

    gain.setTargetValue (bypass->get() ? 1.0f : Decibels::decibelsToGain (gainDb->load()));
    fxAmount.setTargetValue (bypass->get() ? 0.0f : 1.0f);

    for (int done = 0; done < n;)
    {
        const int m = jmin (maxChunk, n - done);
        float* ch[2] { buffer.getWritePointer (0, done), buffer.getWritePointer (numCh - 1, done) };
        processChunk (ch, numCh, m, pos + done, playing);
        done += m;
    }
    expected = pos + n;

    if (gain.isSmoothing() || ! exactlyEqual (gain.getTargetValue(), 1.0f))
        gain.applyGain (buffer, n);

    for (int side = 0; side < 2; ++side)
    {
        const float p = buffer.getMagnitude (jmin (side, numCh - 1), 0, n);
        auto& peak = meters.peak[(size_t) side];
        if (p > peak.load (std::memory_order_relaxed)) peak.store (p, std::memory_order_relaxed);
    }
    meters.playing = playing;
    meters.seconds = (double) (previewing ? previewPos : playing ? expected : pos) / sr;
    meters.activeFx = engine.activeFx();
    meters.pitchUp = engine.pitchIsUp();
}

void ArdoProcessor::processChunk (float* const* ch, int numCh, int n, int64 pos, bool hostPlaying)
{
    const SpinLock::ScopedTryLockType lock (bridge);
    if (lock.isLocked() && changed) { std::swap (pending, live); changed = false; }
    Capture* cap = lock.isLocked() ? pendingCapture : nullptr;
    const double sr = getSampleRate();

    if (cap != nullptr && recording && hostPlaying)
    {
        if (! recordStarted) { cap->origin = pos; recordStarted = true; }
        const int at = cap->length.load (std::memory_order_relaxed);
        const int m = jmin (n, cap->audio.getNumSamples() - at);
        for (int c = 0; c < 2; ++c) FloatVectorOperations::copy (cap->audio.getWritePointer (c, at), ch[jmin (c, numCh - 1)], m);
        cap->length.store (at + m, std::memory_order_release);
        if (m < n) recording = false;
    }

    bool running = hostPlaying;
    if (previewing && cap != nullptr)
    {
        const double ratio = cap->sampleRate / sr;
        const double seek = previewSeek.exchange (-1.0);
        if (seek >= 0) previewPos = (int64) std::llround (seek * sr);
        pos = previewPos;
        for (int c = 0; c < numCh; ++c)
            for (int i = 0; i < n; ++i) ch[c][i] = cap->read (c, (double) (pos + i) * ratio);
        previewPos += n;
        running = true;
        if ((double) previewPos * ratio >= (double) (cap->origin + cap->length.load())) previewing = false;
    }

    const bool blend = fxAmount.isSmoothing() || fxAmount.getTargetValue() < 1.0f;
    if (blend) for (int c = 0; c < numCh; ++c) dry.copyFrom (c, 0, ch[c], n);

    engine.process (ch, numCh, n, pos, running, lastBpm, *live, cap);

    for (int c = 0; c < numCh; ++c)       // un NaN de otro plugin no debe quedar dando vueltas
        for (int i = 0; i < n; ++i) if (! std::isfinite (ch[c][i])) ch[c][i] = 0.0f;

    if (blend)
        for (int i = 0; i < n; ++i)
        {
            const float a = fxAmount.getNextValue();
            for (int c = 0; c < numCh; ++c)
            {
                const float d = dry.getSample (c, i);
                ch[c][i] = a <= 0.0f ? d : d + a * (ch[c][i] - d);
            }
        }
}

//============================================================================== hilo de mensajes
void ArdoProcessor::publish()
{
    auto next = std::make_unique<RegionSet>();
    next->count = jmin ((int) regions.size(), RegionOps::maxRegions);
    for (int i = 0; i < next->count; ++i) next->items[(size_t) i] = regions[(size_t) i];
    {
        const SpinLock::ScopedLockType lock (bridge);
        std::swap (pending, next);        // la version vieja se libera aca, no en el audio
        changed = true;
    }
    ++regionsVersion;
}

void ArdoProcessor::setCapture (std::shared_ptr<Capture> c)
{
    const ScopedLock sl (modelLock);
    {
        const SpinLock::ScopedLockType lock (bridge);
        pendingCapture = c.get();
    }
    std::swap (capture, c);
    ++captureVersion;
}

std::shared_ptr<Capture> ArdoProcessor::getCapture() const { const ScopedLock sl (modelLock); return capture; }

void ArdoProcessor::startRecording()
{
    const double sr = getSampleRate();
    if (sr <= 0) return;
    recording = false; previewing = false;
    auto c = std::make_shared<Capture>();
    c->sampleRate = sr;
    c->audio.setSize (2, (int) (sr * maxCaptureSeconds));
    c->audio.clear();
    setCapture (c);
    recordStarted = false;
    recording = true;
}

void ArdoProcessor::stop() { recording = false; previewing = false; }

void ArdoProcessor::startPreview()
{
    const auto c = getCapture();
    if (c == nullptr || c->length == 0 || meters.playing || recording) return;
    const double a = c->startSeconds(), b = a + c->seconds();
    if (previewSeek < 0) { const double p = meters.seconds; previewSeek = p >= a && p < b - 0.05 ? p : a; }
    previewing = true;
}

Regions ArdoProcessor::getRegions() const { const ScopedLock sl (modelLock); return regions; }

void ArdoProcessor::beginEdit()
{
    const ScopedLock sl (modelLock);
    undoStack.push_back (regions);
    if (undoStack.size() > 100) undoStack.erase (undoStack.begin());
    redoStack.clear();
}

void ArdoProcessor::setRegions (const Regions& r, bool undoable)
{
    const ScopedLock sl (modelLock);
    if (undoable) beginEdit();
    regions = r;
    publish();
}

bool ArdoProcessor::undo()
{
    const ScopedLock sl (modelLock);
    if (undoStack.empty()) return false;
    redoStack.push_back (regions); regions = undoStack.back(); undoStack.pop_back(); publish(); return true;
}

bool ArdoProcessor::redo()
{
    const ScopedLock sl (modelLock);
    if (redoStack.empty()) return false;
    undoStack.push_back (regions); regions = redoStack.back(); redoStack.pop_back(); publish(); return true;
}

//============================================================================== archivos
String ArdoProcessor::importFile (const File& file, double atSeconds)
{
    AudioFormatManager formats; formats.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> r (formats.createReaderFor (file));
    if (r == nullptr || r->sampleRate <= 0 || r->lengthInSamples <= 0) return "No se pudo leer " + file.getFileName();
    auto c = std::make_shared<Capture>();
    const int len = (int) jmin (r->lengthInSamples, (int64) (r->sampleRate * maxCaptureSeconds));
    c->sampleRate = r->sampleRate;
    c->origin = (int64) std::llround (jmax (0.0, atSeconds) * r->sampleRate);
    c->audio.setSize (2, len);
    if (! r->read (&c->audio, 0, len, 0, true, true)) return "No se pudo leer " + file.getFileName();
    if (r->numChannels == 1) c->audio.copyFrom (1, 0, c->audio, 0, 0, len);
    c->length = len;
    stop();
    setCapture (c);
    return {};
}

String ArdoProcessor::exportFile (const File& file)
{
    const auto cap = getCapture();
    const auto painted = getRegions();
    if (cap == nullptr || cap->length == 0) return "Primero graba o importa audio";
    if (recording) return "Primero corta la grabacion";

    constexpr int block = 512;
    const double sr = cap->sampleRate;
    const int len = cap->length, total = len + (int) (sr * 6.0);       // lugar para la cola de Delay y Reverb
    auto set = std::make_unique<RegionSet>();
    set->count = jmin ((int) painted.size(), RegionOps::maxRegions);
    for (int i = 0; i < set->count; ++i) set->items[(size_t) i] = painted[(size_t) i];
    auto fx = std::make_unique<FxEngine>(); fx->prepare (sr, block);

    AudioBuffer<float> out (2, total); out.clear();
    for (int c = 0; c < 2; ++c) out.copyFrom (c, 0, cap->audio, c, 0, len);
    for (int i = 0; i < total; i += block)
    {
        const int n = jmin (block, total - i);
        float* ch[2] { out.getWritePointer (0, i), out.getWritePointer (1, i) };
        fx->process (ch, 2, n, cap->origin + i, i < len, lastBpm, *set, cap.get());
    }
    int end = total;
    while (end > len && out.getMagnitude (end - 1, 1) < 1.0e-4f) --end;
    out.applyGain (Decibels::decibelsToGain (gainDb->load()));

    TemporaryFile temp (file);
    {
        std::unique_ptr<OutputStream> stream = temp.getFile().createOutputStream();
        if (stream == nullptr) return "No se pudo escribir en esa carpeta";
        WavAudioFormat wav;
        auto w = wav.createWriterFor (stream, AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24));
        if (w == nullptr || ! w->writeFromAudioSampleBuffer (out, 0, end)) return "No se pudo escribir el archivo";
    }
    return temp.overwriteTargetFileWithTemporary() ? String() : String ("No se pudo guardar el archivo");
}

//============================================================================== estado
static constexpr int stateMagic = 0x32445241;   // "ARD2"

MemoryBlock ArdoProcessor::encodeCapture()
{
    const int len = capture != nullptr ? capture->length.load() : 0;
    if (len == 0) return {};
    if (encodedVersion == captureVersion && encodedLength == len) return encoded;   // FL guarda seguido

    encodedScale = jmax (1.0f, capture->audio.getMagnitude (0, len));
    AudioBuffer<float> tmp (2, len);
    for (int c = 0; c < 2; ++c) tmp.copyFrom (c, 0, capture->audio.getReadPointer (c), len, 1.0f / encodedScale);
    MemoryBlock mb;
    {
        std::unique_ptr<OutputStream> out = std::make_unique<MemoryOutputStream> (mb, false);
        FlacAudioFormat flac;
        auto w = flac.createWriterFor (out, AudioFormatWriterOptions().withSampleRate (capture->sampleRate)
                                                .withNumChannels (2).withBitsPerSample (24).withQualityOptionIndex (2));
        if (w == nullptr || ! w->writeFromAudioSampleBuffer (tmp, 0, len)) return {};
    }
    encoded = mb; encodedVersion = captureVersion; encodedLength = len;
    return encoded;
}

std::shared_ptr<Capture> ArdoProcessor::decodeCapture (const void* data, size_t size, double sr, int64 origin, float scale)
{
    FlacAudioFormat flac;
    std::unique_ptr<AudioFormatReader> r (flac.createReaderFor (new MemoryInputStream (data, size, false), true));
    if (r == nullptr || r->lengthInSamples <= 0 || (double) r->lengthInSamples > sr * (maxCaptureSeconds + 1.0)) return {};
    auto c = std::make_shared<Capture>();
    c->sampleRate = sr; c->origin = origin;
    c->audio.setSize (2, (int) r->lengthInSamples);
    r->read (&c->audio, 0, (int) r->lengthInSamples, 0, true, true);
    c->audio.applyGain (scale);
    c->length = (int) r->lengthInSamples;
    return c;
}

void ArdoProcessor::getStateInformation (MemoryBlock& dest)
{
    const ScopedLock sl (modelLock);
    XmlElement root ("ARDO");
    if (auto xml = state.copyState().createXml()) root.addChildElement (xml.release());
    auto* session = root.createNewChildElement ("SESSION");
    session->setAttribute ("bpm", lastBpm.load());
    for (auto& r : regions)
    {
        auto* e = session->createNewChildElement ("REGION");
        e->setAttribute ("fx", fxDefs()[(size_t) r.fx].name);
        e->setAttribute ("start", r.start); e->setAttribute ("end", r.end); e->setAttribute ("fade", r.fadeMs);
        for (int i = 0; i < 4; ++i) e->setAttribute ("p" + String (i), r.p[(size_t) i]);
    }
    const auto audio = encodeCapture();
    if (audio.getSize() > 0)
    {
        session->setAttribute ("rate", capture->sampleRate);
        session->setAttribute ("origin", String (capture->origin));
        session->setAttribute ("scale", encodedScale);
    }
    MemoryOutputStream out (dest, false);
    out.writeInt (stateMagic);
    out.writeString (root.toString());
    out.writeInt64 ((int64) audio.getSize());
    out.write (audio.getData(), audio.getSize());
}

void ArdoProcessor::setStateInformation (const void* data, int size)
{
    MemoryInputStream in (data, (size_t) jmax (0, size), false);
    if (size < 4 || in.readInt() != stateMagic)
    {
        if (auto xml = getXmlFromBinary (data, size))          // proyectos guardados con la 0.1
            if (xml->hasTagName (state.state.getType())) state.replaceState (ValueTree::fromXml (*xml));
        return;
    }
    const auto root = parseXML (in.readString());
    if (root == nullptr) return;
    if (auto* p = root->getChildByName (state.state.getType())) state.replaceState (ValueTree::fromXml (*p));

    const ScopedLock sl (modelLock);
    Regions loaded; std::shared_ptr<Capture> cap;
    if (auto* session = root->getChildByName ("SESSION"))
    {
        lastBpm = jlimit (10.0, 999.0, session->getDoubleAttribute ("bpm", 120.0));
        for (auto* e : session->getChildWithTagNameIterator ("REGION"))
            for (int fx = 0; fx < numFx; ++fx)
                if (e->getStringAttribute ("fx") == fxDefs()[(size_t) fx].name)
                {
                    Region r = RegionOps::make (fx);
                    r.start = e->getDoubleAttribute ("start"); r.end = e->getDoubleAttribute ("end");
                    r.fadeMs = jlimit (0.0f, 500.0f, (float) e->getDoubleAttribute ("fade", 8.0));
                    for (size_t i = 0; i < 4; ++i)
                    {
                        const auto& d = fxDefs()[(size_t) fx].params[i];
                        r.p[i] = jlimit (d.min, d.max, (float) e->getDoubleAttribute ("p" + String ((int) i), d.def));
                    }
                    RegionOps::place (loaded, r);
                }
        const int64 bytes = in.readInt64();
        const double sr = session->getDoubleAttribute ("rate");
        if (bytes > 0 && bytes <= in.getNumBytesRemaining() && sr > 0)
            cap = decodeCapture (static_cast<const char*> (data) + in.getPosition(), (size_t) bytes, sr,
                                 session->getStringAttribute ("origin").getLargeIntValue(), (float) session->getDoubleAttribute ("scale", 1.0));
    }
    stop();
    setCapture (cap);
    undoStack.clear(); redoStack.clear();
    setRegions (loaded, false);
}

AudioProcessorEditor* ArdoProcessor::createEditor() { return new ArdoEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ArdoProcessor(); }
