#pragma once
#include "PluginProcessor.h"

struct StreamLook final : juce::LookAndFeel_V4
{
    StreamLook();
    juce::Typeface::Ptr pixel;
    juce::Font font(int pixelSize) const { return juce::Font(juce::FontOptions(pixel).withHeight(float(pixelSize * 12))); }

    juce::Typeface::Ptr getTypefaceForFont(const juce::Font&) override { return pixel; }
    juce::Font getComboBoxFont(juce::ComboBox&) override { return font(2); }
    juce::Font getPopupMenuFont() override { return font(2); }
    juce::Font getLabelFont(juce::Label&) override { return font(2); }
    void drawLabel(juce::Graphics&, juce::Label&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    int getSliderThumbRadius(juce::Slider&) override { return 10; }
    void drawLinearSlider(juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawComboBox(juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
    void drawPopupMenuBackground(juce::Graphics&, int, int) override;
    juce::Rectangle<int> getTooltipBounds(const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    void drawTooltip(juce::Graphics&, const juce::String&, int, int) override;
};

// Lienzo logico de 1200x680 en pixeles de 2 o 4 unidades; el editor lo escala.
class SenderPanel final : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    explicit SenderPanel(SenderProcessor&);
    ~SenderPanel() override;
    void paint(juce::Graphics&) override;
    juce::String getTooltip() override;

private:
    struct Meter { float level = -90, hold = -90; int holdTicks = 0, clipTicks = 0; bool feed(float peak); };
    struct Sprite { juce::Rectangle<int> rect; int ms; };

    void timerCallback() override;
    void refreshReceivers();
    bool isActive() const;
    void paintBackdrop(juce::Graphics&) const;
    void paintMeter(juce::Graphics&, juce::Rectangle<int>, const juce::String&, const Meter (&)[2]) const;
    void paintWave(juce::Graphics&) const;
    void paintRoute(juce::Graphics&) const;
    void paintFooter(juce::Graphics&) const;
    juce::String mascotState() const;
    juce::String hint() const;

    SenderProcessor& proc;
    StreamLook look;
    juce::TextButton connect { "CONNECT" };
    juce::ComboBox destination;
    juce::Slider gain, buffer;
    juce::ToggleButton mute { "MUTE" }, reconnect { "RECONNECT" };
    juce::AudioProcessorValueTreeState::SliderAttachment gainAt, bufferAt;
    juce::AudioProcessorValueTreeState::ButtonAttachment muteAt, reconnectAt;
    juce::TooltipWindow tips { this, 500 };

    Meter in[2], out[2];
    asem::SendClient::Snapshot snap {};
    juce::StringArray codes;
    juce::Image atlas, backdrop; // el fondo fijo se dibuja una vez por escala
    float backdropScale = 0;
    std::map<juce::String, std::vector<Sprite>> sprites;
    juce::String sprite { "IDLE" };
    size_t spriteFrame = 0;
    double spriteMs = 0;
    int ticks = 0;
    uint32_t lastWave = 0;
};

class SenderEditor final : public juce::AudioProcessorEditor
{
public:
    explicit SenderEditor(SenderProcessor&);
    void resized() override;
    void paint(juce::Graphics&) override;

private:
    SenderPanel panel;
};
