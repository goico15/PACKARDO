#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <bit>

using namespace juce;

AudioProcessorValueTreeState::ParameterLayout SenderProcessor::layout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { "sendGainDb", 1 }, "Send Gain", NormalisableRange<float>(-60, 6, 0.1f), 0.0f,
                                                AudioParameterFloatAttributes().withLabel("dB")));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { "sendMute", 1 }, "Send Mute", false));
    l.add(std::make_unique<AudioParameterInt>(ParameterID { "targetBufferMs", 1 }, "Transport Buffer", int(asem::kMinTargetMs), int(asem::kMaxTargetMs), 25,
                                              AudioParameterIntAttributes().withLabel("ms").withAutomatable(false)));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { "reconnect", 1 }, "Auto Reconnect", false, AudioParameterBoolAttributes().withAutomatable(false)));
    return l;
}

SenderProcessor::SenderProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", AudioChannelSet::stereo()).withOutput("Output", AudioChannelSet::stereo())),
      params(*this, nullptr, "AHISEESCUCHA", layout()),
      gainDb(params.getRawParameterValue("sendGainDb")), mute(params.getRawParameterValue("sendMute"))
{
}

bool SenderProcessor::isBusesLayoutSupported(const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet();
    return in == l.getMainOutputChannelSet() && (in == AudioChannelSet::stereo() || in == AudioChannelSet::mono());
}

void SenderProcessor::prepareToPlay(double rate, int block)
{
    hostRate = rate; hostBlock = block;
    client.setHostFormat(uint32_t(rate + 0.5), uint32_t(jmax(0, block)));
    gain.reset(rate, 0.02);
    gain.setCurrentAndTargetValue(*mute > 0.5f ? 0.0f : Decibels::decibelsToGain(gainDb->load()));
    waveMin = waveMax = 0; waveCount = 0;
}

static void raise(std::atomic<float>& a, float v) noexcept
{
    auto cur = a.load(std::memory_order_relaxed);
    while (v > cur && !a.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {}
}

void SenderProcessor::processBlock(AudioBuffer<float>& buffer, MidiBuffer&)
{
    // `buffer` es solo lectura en toda la funcion: la salida del DAW es bit a bit la entrada.
    const int total = buffer.getNumSamples(), inputs = getTotalNumInputChannels();
    const double rate = getSampleRate();
    if (total == 0 || inputs == 0 || buffer.getNumChannels() == 0 || rate <= 0) return;
    ScopedNoDenormals noDenormals;

    const float* l = buffer.getReadPointer(0);
    const float* r = inputs > 1 && buffer.getNumChannels() > 1 ? buffer.getReadPointer(1) : l;
    const bool send = client.wantsAudio() && !isNonRealtime();
    const auto t0 = asem::nowNs();
    gain.setTargetValue(*mute > 0.5f ? 0.0f : Decibels::decibelsToGain(gainDb->load(std::memory_order_relaxed), -120.0f));

    float inPk[2] {}, outPk[2] {};
    for (int at = 0; at < total;)
    {
        const int n = jmin(kScratch, total - at);
        float peak = 0;
        for (int i = 0; i < n; ++i)
        {
            float a = l[at + i], b = r[at + i];
            if (!std::isfinite(a)) a = 0; // solo en la copia
            if (!std::isfinite(b)) b = 0;
            inPk[0] = jmax(inPk[0], std::abs(a)); inPk[1] = jmax(inPk[1], std::abs(b));
            const float mono = 0.5f * (a + b);
            waveMin = jmin(waveMin, mono); waveMax = jmax(waveMax, mono);
            if (++waveCount >= kWaveStep)
            {
                const auto w = wavePos.load(std::memory_order_relaxed);
                wave[w % kWave].store(uint64_t(std::bit_cast<uint32_t>(waveMin)) << 32 | std::bit_cast<uint32_t>(waveMax), std::memory_order_relaxed);
                wavePos.store(w + 1, std::memory_order_release);
                waveMin = waveMax = 0; waveCount = 0;
            }
            const float g = gain.getNextValue();
            a *= g; b *= g;
            scratch[i * 2] = a; scratch[i * 2 + 1] = b;
            outPk[0] = jmax(outPk[0], std::abs(a)); outPk[1] = jmax(outPk[1], std::abs(b));
            peak = jmax(peak, std::abs(a), std::abs(b));
        }
        if (send)
            client.push(scratch, uint32_t(n), uint32_t(rate + 0.5), uint32_t(total), t0 + uint64_t(at * 1e9 / rate), peak);
        at += n;
    }
    for (int c = 0; c < 2; ++c) { raise(inputPeak[c], inPk[c]); if (send) raise(sendPeak[c], outPk[c]); }
}

void SenderProcessor::connectTo(const String& code)
{
    destination = code;
    client.connect(code.toStdString(), uint32_t(params.getRawParameterValue("targetBufferMs")->load()), *params.getRawParameterValue("reconnect") > 0.5f);
}

void SenderProcessor::getStateInformation(MemoryBlock& out)
{
    // Solo ajustes. Ni la conexion ni el receptor elegido se guardan: abrir un proyecto nunca empieza a enviar.
    auto state = params.copyState();
    state.setProperty("version", 1, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, out);
}

void SenderProcessor::setStateInformation(const void* data, int size)
{
    if (auto xml = getXmlFromBinary(data, size))
        if (xml->hasTagName(params.state.getType())) params.replaceState(ValueTree::fromXml(*xml));
}

AudioProcessorEditor* SenderProcessor::createEditor() { return new SenderEditor(*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SenderProcessor(); }
