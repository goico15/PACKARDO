#pragma once
#include "DSP/Analyzer.h"
#include "State/Params.h"
#include <juce_audio_formats/juce_audio_formats.h>

// Lo que se muestra y se copia: el resultado mas lo que eligio el usuario.
struct Shown { int key = -1; double bpm = 0; bool keyManual = false, tempoManual = false, tap = false, keySaved = false, tempoSaved = false; };
enum class FileState { none, running, done, failed, cancelled };

class QmeeProcessor final : public juce::AudioProcessor
{
public:
    QmeeProcessor();
    ~QmeeProcessor() override;
    const juce::String getName() const override { return "QUE MIERDA ESTOY ESCUCHANDO"; }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void prepareToPlay (double sampleRate, int maxBlock) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- todo lo que sigue es para el hilo de mensajes
    float value (const char* id) const { return state.getRawParameterValue (id)->load(); }
    bool on (const char* id) const { return value (id) > 0.5f; }
    void set (const char* id, float plainValue);
    Analysis getResult() const;
    Shown shown (const Analysis&) const;
    void resetAnalysis();
    void selectKey (int key);  void selectTempo (double bpm);       // -1 / 0: volver a lo detectado
    void tap (double nowMs);
    juce::String copyText() const;
    juce::String exportText (bool json) const;

    void analyzeFile (const juce::File&);
    void cancelFile();
    FileState fileState() const { return fileStatus; }
    float fileProgress() const { return progress; }
    juce::String fileMessage() const;                 // nombre del archivo o motivo del error
    bool waitUntilAnalyzed (int timeoutMs) const;     // pruebas: espera a que el analisis alcance al audio

    juce::AudioProcessorValueTreeState state;
    std::atomic<float> peak { 0 }, rms { 0 };         // peak: la interfaz lo vuelve a 0
    std::atomic<double> hostBpm { 0 }; std::atomic<int> hostNum { 0 }, hostDen { 0 }, overflows { 0 };

private:
    struct Worker final : juce::Thread { explicit Worker (QmeeProcessor& p) : Thread ("QMEE analisis"), owner (p) {} void run() override; QmeeProcessor& owner; };
    struct FileJob final : juce::Thread { explicit FileJob (QmeeProcessor& p) : Thread ("QMEE archivo"), owner (p) {} void run() override; juce::File file; QmeeProcessor& owner; };
    bool drain();                                     // hilo de analisis; true si trabajo
    AnalyzerSettings settings() const;
    void publish (const Analysis&, const std::vector<ChordEvent>&, bool fromFile);
    void finishFile (FileState, const juce::String&);

    // audio -> analisis, sin bloqueos
    juce::AbstractFifo fifo { 1 << 18 }; std::vector<float> ringL, ringR; std::atomic<bool> gap { false }, resetFlag { false }; std::atomic<int> pending { 0 };
    juce::CriticalSection work;                       // analizadores: nunca lo toma el hilo de audio
    std::unique_ptr<Analyzer> live, fromFile; double rate = 0; bool wasFeeding = false; AnalyzerSettings fileSettings; float meanPower = 0;
    juce::CriticalSection resultLock; Analysis liveResult, fileResult; std::vector<ChordEvent> liveChords, fileChords; juce::String message;
    std::atomic<FileState> fileStatus { FileState::none }; std::atomic<float> progress { 0 };
    int selKey = -1; double selBpm = 0, tapBpm = 0; std::vector<double> taps;
    std::array<std::atomic<float>*, 8> raw {};
    Worker worker { *this }; FileJob job { *this };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (QmeeProcessor)
};
