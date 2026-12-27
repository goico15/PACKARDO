#include "PluginProcessor.h"
#include "UI/PluginEditor.h"
using namespace juce;

static const char* const rawIds[] { ids::key, ids::scale, ids::noteMask, ids::inputType, ids::speed, ids::humanize, ids::strength, ids::vibAmt,
                                    ids::vibRate, ids::vibDepth, ids::vibOnset, ids::vibRise, ids::reference, ids::output, ids::quality, ids::bypass };

TrollProcessor::TrollProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo()).withOutput ("Output", AudioChannelSet::stereo())),
      state (*this, nullptr, "autoTROLL", createLayout())
{
    for (size_t i = 0; i < raw.size(); ++i) raw[i] = state.getRawParameterValue (rawIds[i]);
    updateLatency();
    startTimer (100);       // el cambio de calidad se informa desde aca, nunca desde el hilo de audio
}

bool TrollProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto o = l.getMainOutputChannelSet();
    return (o == AudioChannelSet::mono() || o == AudioChannelSet::stereo()) && l.getMainInputChannelSet() == o;
}

EngineParams TrollProcessor::readParams() const
{
    auto v = [this] (int i) { return raw[(size_t) i]->load (std::memory_order_relaxed); };
    static constexpr float lo[] { 70, 60, 100, 180 }, hi[] { 1000, 350, 600, 1000 };
    EngineParams e; const int type = jlimit (0, 3, (int) v (3));
    e.mask = scaleMask ((int) v (0), (int) v (1), (int) v (2)); e.fMin = lo[type]; e.fMax = hi[type];
    e.speedMs = v (4); e.humanize = v (5) * 0.01f; e.strength = v (6) * 0.01f;
    e.vibAmount = v (7) * 0.01f; e.vibRate = v (8); e.vibDepth = v (9); e.vibOnsetMs = v (10); e.vibRiseMs = v (11);
    e.a4 = v (12); e.highQuality = v (14) > 0.5f;
    return e;
}

void TrollProcessor::prepareToPlay (double sampleRate, int)
{
    engine.setParams (readParams()); engine.prepare (sampleRate);
    gain.reset (sampleRate, 0.02); gain.setCurrentAndTargetValue (Decibels::decibelsToGain (raw[13]->load()));
    bypassMix.reset (sampleRate, 0.01); bypassMix.setCurrentAndTargetValue (raw[15]->load() > 0.5f ? 1.0f : 0.0f);
    updateLatency();
}

void TrollProcessor::updateLatency()
{
    const double sr = getSampleRate() > 0 ? getSampleRate() : 44100.0;
    const int want = PitchEngine::latencyFor (sr, value (ids::quality) > 0.5f);
    if (want != getLatencySamples()) setLatencySamples (want);
}

void TrollProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    const int channels = jmin (2, getTotalNumInputChannels(), buffer.getNumChannels());
    for (int c = channels; c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, buffer.getNumSamples());
    if (channels == 0) return;
    engine.setParams (readParams());
    gain.setTargetValue (Decibels::decibelsToGain (raw[13]->load()));
    bypassMix.setTargetValue (raw[15]->load() > 0.5f ? 1.0f : 0.0f);

    float* data[2] { buffer.getWritePointer (0), channels > 1 ? buffer.getWritePointer (1) : nullptr };
    float in[2] {}, wet[2] {}, dry[2] {}, top = 0;
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        for (int c = 0; c < channels; ++c) in[c] = data[c][i];
        engine.processSample (in, wet, dry, channels);
        const float g = gain.getNextValue(), m = bypassMix.getNextValue();
        for (int c = 0; c < channels; ++c)
        {
            const float y = m <= 0.0f ? wet[c] * g : m >= 1.0f ? dry[c] : wet[c] * g * (1.0f - m) + dry[c] * m;
            data[c][i] = y; top = jmax (top, std::abs (y));
        }
    }
    if (top > peak.load (std::memory_order_relaxed)) peak.store (top, std::memory_order_relaxed);
}

void TrollProcessor::set (const char* id, float v)
{
    auto* p = state.getParameter (id); p->beginChangeGesture(); p->setValueNotifyingHost (p->convertTo0to1 (v)); p->endChangeGesture();
}

void TrollProcessor::applyPreset (int i)       // no toca Key, Scale, Output ni nada visual
{
    const auto& p = presets()[(size_t) i];
    set (ids::speed, p.speed); set (ids::humanize, p.humanize); set (ids::strength, p.strength); set (ids::vibAmt, p.vibrato);
    set (ids::vibRate, p.rate); set (ids::vibDepth, p.depth); set (ids::vibOnset, p.onset); set (ids::vibRise, 80);
}
int TrollProcessor::currentPreset() const
{
    auto is = [this] (const char* id, float v) { return std::abs (value (id) - v) < 0.06f; };
    for (size_t i = 0; i < presets().size(); ++i)
        if (const auto& p = presets()[i]; is (ids::speed, p.speed) && is (ids::humanize, p.humanize) && is (ids::strength, p.strength) && is (ids::vibAmt, p.vibrato)
            && is (ids::vibRate, p.rate) && is (ids::vibDepth, p.depth) && is (ids::vibOnset, p.onset) && is (ids::vibRise, 80)) return (int) i;
    return -1;
}

void TrollProcessor::getStateInformation (MemoryBlock& out)
{
    auto t = state.copyState(); t.setProperty ("version", 1, nullptr);
    if (auto xml = t.createXml()) copyXmlToBinary (*xml, out);
}
void TrollProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size)) if (xml->hasTagName (state.state.getType())) state.replaceState (ValueTree::fromXml (*xml));
}

AudioProcessorEditor* TrollProcessor::createEditor() { return new TrollEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TrollProcessor(); }
