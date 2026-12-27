#pragma once
#include "../PluginProcessor.h"
#include "Mascot.h"
#include <juce_audio_utils/juce_audio_utils.h>

struct TvLook final : juce::LookAndFeel_V4
{
    TvLook();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawLabel (juce::Graphics&, juce::Label&) override;
    juce::Slider::SliderLayout getSliderLayout (juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int, int) override;
    juce::Image knob;
};

class QmeeCanvas final : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit QmeeCanvas (QmeeProcessor&);
    ~QmeeCanvas() override;
    void paint (juce::Graphics&) override;
    void refresh (double dt);                       // lee el resultado y mueve la mascota
    void setCompact (bool);
    void openSettings (bool);
    void clickKey (int chip); void clickTempo (int chip);
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray&, int, int) override;
    bool compact = false; MascotLogic mascot;

private:
    using G = juce::Graphics; using APVTS = juce::AudioProcessorValueTreeState;
    struct Pane final : Component, juce::SettableTooltipClient { std::function<void (G&, juce::Rectangle<int>)> draw; std::function<void()> click; void paint (G& g) override { if (draw) draw (g, getLocalBounds()); } void mouseDown (const juce::MouseEvent&) override { if (click) click(); } };
    struct Tool final : juce::Button      // boton del kit: normal, encima, apretado, elegido, foco
    {
        Tool (QmeeCanvas& c, const juce::String& t, int i) : Button (t), owner (c), icon (i) { setMouseClickGrabsKeyboardFocus (false); }
        void paintButton (G&, bool, bool) override; QmeeCanvas& owner; int icon; bool lit = false, hot = false, small = false; juce::String text2;
    };
    void timerCallback() override;
    void layout();
    void panel (G&, juce::Rectangle<int>, const juce::Image&) const;
    void icon (G&, int index, int x, int y, int size) const;
    void drawTv (G&, juce::Rectangle<int>); void drawCard (G&, juce::Rectangle<int>, bool key); void drawChroma (G&, juce::Rectangle<int>); void drawGrid (G&, juce::Rectangle<int>);
    void drawStatus (G&, juce::Rectangle<int>); void drawFooter (G&, juce::Rectangle<int>);
    void chooseFile(); void exportFile (bool json); juce::String statusText (juce::Colour&) const;
    void addField (const char* id, const char* label, const char* tip); void addToggle (const char* id, const char* label, const char* tip);

    QmeeProcessor& proc; TvLook look;
    juce::Image atlas, tv, word, icons, scan, tile, cream, aqua, deep, btn[5];
    Pane screen, keyCard, tempoCard, camelotCard, relativeCard, status, chroma, grid, footer, sheet;
    Tool live, file, analyze, hold, reset, copy, gear, tapButton, closeButton, json, csv;
    juce::OwnedArray<Tool> keyChips, tempoChips;
    struct Field { std::unique_ptr<juce::Slider> slider; std::unique_ptr<APVTS::SliderAttachment> link; juce::String label; };
    std::vector<Field> fields; juce::OwnedArray<juce::ToggleButton> toggles; std::vector<std::unique_ptr<APVTS::ButtonAttachment>> toggleLinks;
    juce::Slider historyDial, sensitivityDial; juce::ComboBox pref;
    std::unique_ptr<APVTS::SliderAttachment> historyLink, sensitivityLink; std::unique_ptr<APVTS::ComboBoxAttachment> prefLink;
    std::unique_ptr<juce::FileChooser> chooser; juce::TooltipWindow tips { this, 600 };

    Analysis r; Shown s; float peakDb = -100, rmsDb = -100; double clipHold = 0, copied = 0, lastTime = 0, faceClock = 0, viewAge = 0, lastView = -1; FileState lastFile = FileState::none;
    juce::String keyShown, tempoShown, statusShown, footShown, chromaShown; std::pair<int, int> faceShown { -1, -1 }; bool settingsOpen = false; int panels = -1;
};

class QmeeEditor final : public juce::AudioProcessorEditor
{
public:
    explicit QmeeEditor (QmeeProcessor&);
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff00474d)); }
    QmeeCanvas canvas;
};
