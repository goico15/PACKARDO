#pragma once
#include "../Core/SendClient.h"
#include <juce_audio_utils/juce_audio_utils.h>

class SenderProcessor final : public juce::AudioProcessor
{
public:
    SenderProcessor();

    void prepareToPlay(double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    // Bypass: el audio sigue pasando igual y se detiene el envio.
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "AHI SE ESCUCHA MEJOR?"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    void connectTo(const juce::String& code);
    juce::String destination; // solo hilo de mensajes; no se guarda en el proyecto

    juce::AudioProcessorValueTreeState params;
    asem::SendClient client;

    // Audio -> UI. La UI lee y vacia el pico acumulado.
    std::atomic<float> inputPeak[2] {}, sendPeak[2] {};
    static constexpr int kWave = 512, kWaveStep = 512;
    std::atomic<uint64_t> wave[kWave] {}; // min y max float32 empaquetados
    std::atomic<uint32_t> wavePos { 0 };
    std::atomic<double> hostRate { 0 };
    std::atomic<int> hostBlock { 0 };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    std::atomic<float>*gainDb, *mute;
    juce::SmoothedValue<float> gain;
    static constexpr int kScratch = 1024;
    float scratch[kScratch * 2] {};
    float waveMin = 0, waveMax = 0;
    int waveCount = 0;
};
