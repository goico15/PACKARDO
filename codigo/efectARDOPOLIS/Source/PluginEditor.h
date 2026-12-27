#pragma once
#include "PluginProcessor.h"

class PixelButton final : public juce::Button
{
public:
    PixelButton (const juce::String& text, const juce::Image& icon, juce::Colour accent, bool iconOnly = false);
    void paintButton (juce::Graphics&, bool over, bool down) override;
    void mouseDown (const juce::MouseEvent& e) override { draggedOut = false; juce::Button::mouseDown (e); }
    void mouseDrag (const juce::MouseEvent&) override;
    void clicked() override { if (! draggedOut && onPress) onPress(); }
    std::function<void()> onDragOut, onPress;    // onDragOut: arrastrar hacia afuera del plugin
private:
    juce::Image icon; juce::Colour accent; bool iconOnly, draggedOut = false;
};

class PixelKnobLook final : public juce::LookAndFeel_V4
{
public:
    PixelKnobLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float, float, juce::Slider&) override;
private:
    juce::Image atlas;
};

enum class Tool { select, brush, eraser, split };

// Regla, onda y zonas pintadas.
class TimelineView final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit TimelineView (ArdoProcessor&);
    void paint (juce::Graphics&) override;
    void refresh();
    void zoom (double factor, double aroundSeconds);
    void zoomCentre (double factor) { zoom (factor, viewStart + viewLength * 0.5); }
    void fit();
    void cycleSnap();
    juce::String snapName() const;
    bool deleteSelected();
    void select (int id);

    // Gestos separados del mouse para poder probarlos.
    void gestureStart (juce::Point<float>, bool erase);
    void gestureMove (juce::Point<float>);
    void gestureEnd();

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent& e) override { gestureMove (e.position); }
    void mouseUp (const juce::MouseEvent&) override { gestureEnd(); }
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    float xOf (double t) const { return (float) ((t - viewStart) / viewLength * getWidth()); }
    double timeOf (float x) const { return viewStart + (double) x / getWidth() * viewLength; }

    Tool tool = Tool::brush;
    Region brush = RegionOps::make (fxReverse);
    int selected = 0;
    double cursor = -1;
    std::function<void()> onSelectionChanged;
    static constexpr int rulerHeight = 42;

private:
    enum class Drag { none, paint, erase, move, left, right, ruler };
    double snapped (double) const;
    double beatToTime (double beat) const;
    void updatePeaks (const Capture&);
    void preview (Regions&) const;

    ArdoProcessor& proc;
    double viewStart = 0, viewLength = 16;
    int snapIndex = 3;
    Drag drag = Drag::none;
    double dragA = 0, dragB = 0; bool moved = false; float downX = 0;
    Region original;
    std::vector<juce::Range<float>> peaks;
    int peakVersion = -1; bool wasRecording = false;
};

// Toda la interfaz se dibuja sobre un lienzo de 1200x760 que el editor escala.
class ArdoCanvas final : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    static constexpr int W = 1200, H = 760;
    explicit ArdoCanvas (ArdoProcessor&);
    ~ArdoCanvas() override;
    void paint (juce::Graphics&) override;
    void refresh();
    void chooseFx (int);
    void applyPreset (int);
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    TimelineView timeline;
    juce::OwnedArray<juce::Slider> knobs;   // 4 parametros + FADE

private:
    void timerCallback() override { refresh(); }
    void drawMascot (juce::Graphics&);
    void drawMeters (juce::Graphics&);
    void loadKnobs();
    void knobMoved (int);
    void setTool (Tool);
    void showPresets();
    void importDialog(); void exportDialog(); void dragOut();
    void importNow (const juce::File&);
    void finished (const juce::String& error, const juce::String& ok);

    ArdoProcessor& proc;
    PixelKnobLook knobLook;
    juce::Image logo, mascot, scanlines;
    juce::OwnedArray<PixelButton> buttons, effects;
    PixelButton *rec = nullptr, *play = nullptr, *stopB = nullptr, *undoB = nullptr, *redoB = nullptr,
                *bypassButton = nullptr, *performanceButton = nullptr, *snapB = nullptr, *exportB = nullptr, *presetB = nullptr;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String notice; int noticeHold = 0, successHold = 0; bool noticeIsError = false;
    std::array<PixelButton*, 4> tools {};
    std::array<Region, numFx> brushes;
    Region shown;                           // lo que muestran las perillas
    bool showingRegion = false;
    juce::Slider output;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outputAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;
    juce::TooltipWindow tooltips { this, 600 };

    std::array<float, 2> level {};
    int frame = 0, clipHold = 0, seenRegions = -1;
    double bpm = 0.0, seconds = 0.0;
    bool playing = false;
    juce::String status { "READY" };
    juce::Rectangle<int> signalArea { 956, 511, 236, 189 }, inspector { 300, 511, 650, 189 };
};

class ArdoEditor final : public juce::AudioProcessorEditor
{
public:
    explicit ArdoEditor (ArdoProcessor&);
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }
    ArdoCanvas canvas;
};
