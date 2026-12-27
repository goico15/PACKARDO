#pragma once
#include "State/Params.h"

class TrollProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    TrollProcessor();
    ~TrollProcessor() override { stopTimer(); }
    const juce::String getName() const override { return "autoTROLL"; }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void prepareToPlay (double sampleRate, int maxBlock) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return state.getParameter (ids::bypass); }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    float value (const char* id) const { return state.getRawParameterValue (id)->load(); }
    void set (const char* id, float plainValue);          // hilo de mensajes, avisa al host
    int activeMask() const { return scaleMask ((int) value (ids::key), (int) value (ids::scale), (int) value (ids::noteMask)); }
    void applyPreset (int);
    int currentPreset() const;                            // -1 si las perillas no coinciden con ninguno
    void updateLatency();                                 // hilo de mensajes

    juce::AudioProcessorValueTreeState state;
    PitchEngine engine;
    std::atomic<float> peak { 0 };                        // la interfaz lo vuelve a 0

private:
    void timerCallback() override { updateLatency(); }
    EngineParams readParams() const;
    std::array<std::atomic<float>*, 16> raw {};
    juce::SmoothedValue<float> gain, bypassMix;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TrollProcessor)
};
