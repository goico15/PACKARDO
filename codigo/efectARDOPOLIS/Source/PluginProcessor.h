#pragma once
#include "FxEngine.h"
#include <memory>

class ArdoProcessor final : public juce::AudioProcessor
{
public:
    static constexpr double maxCaptureSeconds = 120.0;

    ArdoProcessor();
    const juce::String getName() const override { return "efectARDOPOLIS"; }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void prepareToPlay (double sampleRate, int maxBlock) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypass; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 6.0; }   // cola de Delay y Reverb
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Audio -> interfaz. Solo atomics: el hilo de audio nunca espera a la GUI.
    struct Meters
    {
        std::array<std::atomic<float>, 2> peak {};
        std::atomic<double> bpm { 0.0 }, seconds { 0.0 }, beatOffset { 0.0 };
        std::atomic<bool> playing { false };
        std::atomic<int> activeFx { -1 };
        std::atomic<bool> pitchUp { false };
    };
    Meters meters;
    juce::AudioProcessorValueTreeState state;

    // --- Interfaz -> audio (hilo de mensajes) ---
    void startRecording();
    void stop();                       // corta grabacion y preescucha
    void startPreview();
    void setPreviewPosition (double seconds) { previewSeek = seconds; }
    bool isRecording() const { return recording; }
    bool isPreviewing() const { return previewing; }

    Regions getRegions() const;
    void setRegions (const Regions&, bool undoable);
    void beginEdit();                  // guarda un punto de deshacer antes de mover una perilla
    bool undo(); bool redo();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }

    juce::String importFile (const juce::File&, double atSeconds);   // devuelve el error, o vacio
    juce::String exportFile (const juce::File&);                     // WAV 24 bits con los efectos

    std::shared_ptr<Capture> getCapture() const;   // no llamar desde el hilo de audio
    int getCaptureVersion() const { return captureVersion; }
    int getRegionsVersion() const { return regionsVersion; }
    double projectBpm() const { return lastBpm; }

private:
    void setCapture (std::shared_ptr<Capture>);
    void publish();
    void processChunk (float* const* ch, int numCh, int n, juce::int64 pos, bool hostPlaying);
    juce::MemoryBlock encodeCapture();
    static std::shared_ptr<Capture> decodeCapture (const void*, size_t, double sr, juce::int64 origin, float scale);

    juce::AudioParameterBool* bypass = nullptr;
    std::atomic<float>* gainDb = nullptr;
    juce::SmoothedValue<float> gain, fxAmount;

    juce::CriticalSection modelLock;   // nunca lo toca el hilo de audio
    Regions regions;
    std::vector<Regions> undoStack, redoStack;
    std::shared_ptr<Capture> capture;
    std::atomic<int> captureVersion { 0 }, regionsVersion { 0 };
    juce::MemoryBlock encoded; int encodedVersion = -1, encodedLength = -1; float encodedScale = 1;

    // Puente: el audio solo hace try-lock. Si falla, usa lo que ya tenia.
    juce::SpinLock bridge;
    std::unique_ptr<RegionSet> pending, live;
    Capture* pendingCapture = nullptr;
    bool changed = false;

    std::atomic<bool> recording { false }, previewing { false }, recordStarted { false };
    std::atomic<double> previewSeek { -1.0 }, lastBpm { 120.0 };
    FxEngine engine;
    juce::AudioBuffer<float> dry;
    int maxChunk = 512;
    juce::int64 expected = 0, lastReported = -1, previewPos = 0;
    bool wasPlaying = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArdoProcessor)
};
