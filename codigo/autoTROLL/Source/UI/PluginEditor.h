#pragma once
#include "../PluginProcessor.h"
#include "Mascot.h"

struct PaperLook final : juce::LookAndFeel_V4
{
    PaperLook();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawLabel (juce::Graphics&, juce::Label&) override;
    juce::Slider::SliderLayout getSliderLayout (juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    juce::Font getLabelFont (juce::Label&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int, int) override;
    juce::Image knob, bigKnob;
};

struct Knob final : juce::Slider     // perilla con numero editable
{
    explicit Knob (bool isBig) : big (isBig) { setSliderStyle (RotaryVerticalDrag); setMouseClickGrabsKeyboardFocus (false); setMouseDragSensitivity (220); }
    const bool big;
};

class TrollCanvas final : public juce::Component, private juce::Timer
{
public:
    static constexpr int W = 1000, closedH = 620, openH = 770;
    explicit TrollCanvas (TrollProcessor&);
    ~TrollCanvas() override;
    void paint (juce::Graphics&) override;
    void refresh (double dt);            // lee el audio y mueve la mascota
    void setAdvanced (bool);
    void toggleNote (int pitchClass);
    bool advanced = false;
    std::function<void()> onHeight;
    MascotLogic mascot;

private:
    struct Paper final : Component { explicit Paper (TrollCanvas& c) : owner (c) { setInterceptsMouseClicks (false, false); setBufferedToImage (true); } void paint (juce::Graphics&) override; TrollCanvas& owner; };
    struct Face final : Component, juce::SettableTooltipClient { explicit Face (TrollCanvas& c) : owner (c) {} void paint (juce::Graphics&) override; void mouseDown (const juce::MouseEvent&) override; TrollCanvas& owner; };
    struct Pitch final : Component { explicit Pitch (TrollCanvas& c) : owner (c) { setInterceptsMouseClicks (false, false); } void paint (juce::Graphics&) override; TrollCanvas& owner; };
    struct Note final : juce::Button { Note (TrollCanvas& c, int k) : Button (noteNames()[k]), owner (c), pc (k) { setMouseClickGrabsKeyboardFocus (false); onClick = [this] { owner.toggleNote (pc); }; }
                                       void paintButton (juce::Graphics&, bool, bool) override; TrollCanvas& owner; int pc; };
    struct Bar final : juce::Button { explicit Bar (TrollCanvas& c) : Button ("Advanced"), owner (c) { setMouseClickGrabsKeyboardFocus (false); } void paintButton (juce::Graphics&, bool, bool) override; TrollCanvas& owner; };
    using APVTS = juce::AudioProcessorValueTreeState;
    struct Field { std::unique_ptr<Knob> slider; std::unique_ptr<APVTS::SliderAttachment> link; juce::String label; bool inAdvanced; };

    void timerCallback() override;
    Knob& addField (const char* id, const char* label, juce::Rectangle<int>, int style, bool inAdvanced, const char* tip);
    void addCombo (juce::ComboBox&, juce::StringArray, juce::Rectangle<int>, const char* tip);
    void addToggle (juce::ToggleButton&, const char* text, const char* id, juce::Rectangle<int>, const char* tip);

    TrollProcessor& proc;
    PaperLook look;
    Paper paper { *this }; Face face { *this }; Pitch pitch { *this }; Bar bar { *this };
    juce::OwnedArray<Note> notes;
    std::vector<Field> fields;
    juce::ComboBox key, scale, input, preset, quality;
    juce::ToggleButton bypass, voidMode, performance;
    std::vector<std::unique_ptr<APVTS::ComboBoxAttachment>> comboLinks;
    std::vector<std::unique_ptr<APVTS::ButtonAttachment>> buttonLinks;
    juce::Image atlas;
    juce::TooltipWindow tips { this, 600 };

    // foto de lo que se muestra
    bool voiced = false; float midi = 0, cents = 0; int target = -1, mask = 0, detected = -1; float hold = 0; bool clipping = false;
    std::pair<int, int> shownFace { -1, -1 }; double faceClock = 0, lastTime = 0;
};

class TrollEditor final : public juce::AudioProcessorEditor
{
public:
    explicit TrollEditor (TrollProcessor&);
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xfff7f2e4)); }
    TrollCanvas canvas;
private:
    void applyHeight (bool keepWidth);
};
