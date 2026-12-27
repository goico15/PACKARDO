#include "PluginEditor.h"
#include "BinaryData.h"
using namespace juce;

namespace
{
    const Colour paperCol (0xfff7f2e4), ink (0xff171820), red (0xffc93435), blue (0xff234aae), pale (0xffd9e6f2), grey (0xff77756f);
    Font mono (float h, bool bold = true) { return Font (FontOptions ("Consolas", h, bold ? Font::bold : Font::plain)); }
    Image load (const char* name) { int n = 0; const char* d = BinaryData::getNamedResource (name, n); return ImageFileFormat::loadFrom (d, (size_t) n); }

    void sprite (Graphics& g, const Image& im, int x, int y, int w, int h) { g.setOpacity (1.0f); g.drawImage (im, x, y, w, h, 0, 0, im.getWidth(), im.getHeight()); }

    // Texto pixelado: se dibuja chico, sin suavizado, y se agranda.
    void pixelText (Graphics& g, const String& t, Rectangle<int> area, float height, int px, Colour c, Justification j)
    {
        const int w = area.getWidth() / px, h = area.getHeight() / px;
        Image im (Image::ARGB, w, h, true, SoftwareImageType());
        { Graphics s (im); s.setColour (Colours::white); s.setFont (mono (height / (float) px)); s.drawText (t, 0, 0, w, h, j, false); }
        Image::BitmapData d (im, Image::BitmapData::readWrite);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) d.setPixelColour (x, y, d.getPixelColour (x, y).getAlpha() > 105 ? c : Colours::transparentBlack);
        g.setOpacity (1.0f); g.drawImage (im, area.getX(), area.getY(), w * px, h * px, 0, 0, w, h);
    }

    // Caja de borde duro con esquinas "pixel".
    void box (Graphics& g, Rectangle<int> r, Colour fill, Colour line, int t = 2)
    {
        g.setColour (fill); g.fillRect (r.reduced (t));
        g.setColour (line);
        g.fillRect (r.getX() + t, r.getY(), r.getWidth() - 2 * t, t); g.fillRect (r.getX() + t, r.getBottom() - t, r.getWidth() - 2 * t, t);
        g.fillRect (r.getX(), r.getY() + t, t, r.getHeight() - 2 * t); g.fillRect (r.getRight() - t, r.getY() + t, t, r.getHeight() - 2 * t);
    }
    void hatch (Graphics& g, Rectangle<int> r, Colour c, int gap)
    {
        Graphics::ScopedSaveState s (g); g.reduceClipRegion (r); g.setColour (c);
        for (int x = r.getX() - r.getHeight(); x < r.getRight(); x += gap) g.drawLine ((float) x, (float) r.getBottom(), (float) (x + r.getHeight()), (float) r.getY(), 2.0f);
    }
}

//============================================================================== look
PaperLook::PaperLook() : knob (load ("knob_standard_atlas_png")), bigKnob (load ("knob_vibrato_atlas_png"))
{
    setColour (PopupMenu::backgroundColourId, paperCol); setColour (PopupMenu::textColourId, ink);
    setColour (PopupMenu::highlightedBackgroundColourId, blue); setColour (PopupMenu::highlightedTextColourId, Colours::white);
    setColour (ComboBox::textColourId, ink); setColour (Label::textColourId, ink); setColour (ToggleButton::textColourId, ink);
    setColour (TextEditor::textColourId, ink); setColour (TextEditor::backgroundColourId, Colours::white); setColour (TextEditor::highlightColourId, pale);
    setColour (TextEditor::highlightedTextColourId, ink); setColour (Label::textWhenEditingColourId, ink); setColour (CaretComponent::caretColourId, red);
    setColour (TextEditor::focusedOutlineColourId, blue); setColour (Slider::textBoxTextColourId, ink); setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
}
void PaperLook::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider& s)
{
    const bool big = static_cast<Knob&> (s).big; const int size = big ? 64 : 48, side = jmin (w, h), f = jlimit (0, 40, roundToInt (pos * 40.0f));
    g.setImageResamplingQuality (Graphics::lowResamplingQuality); g.setOpacity (1.0f);
    g.drawImage (big ? bigKnob : knob, x + (w - side) / 2, y, side, side, (f % 8) * size, (f / 8) * size, size, size);
    if (s.hasKeyboardFocus (false)) { g.setColour (blue); g.drawRect (x + (w - side) / 2, y, side, side, 2); }
}
void PaperLook::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider& s)
{
    const int cy = y + h / 2, p = roundToInt (pos);
    g.setColour (ink); g.fillRect (x, cy - 1, w, 2);
    for (int i = 0; i <= 10; ++i) g.fillRect (x + (w - 2) * i / 10, cy - (i % 5 == 0 ? 6 : 4), 2, 4);
    g.setColour (blue); g.fillRect (x, cy - 1, jmax (0, p - x), 3);
    box (g, { p - 6, cy - 10, 12, 20 }, s.isMouseOverOrDragging() ? pale : paperCol, ink);
}
Slider::SliderLayout PaperLook::getSliderLayout (Slider& s)
{
    auto r = s.getLocalBounds();
    if (s.isRotary())
    {
        const int bh = static_cast<Knob&> (s).big ? 34 : 28, bw = static_cast<Knob&> (s).big ? 96 : 84;
        return { r.withTrimmedBottom (bh + 2), Rectangle<int> (r.getCentreX() - bw / 2, r.getBottom() - bh, bw, bh) };
    }
    return { r.withTrimmedRight (92).reduced (8, 0), r.removeFromRight (82) };
}
Label* PaperLook::createSliderTextBox (Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s); l->setFont (mono (static_cast<Knob&> (s).big ? 24.0f : 18.0f)); l->setJustificationType (Justification::centred); return l;
}
Font PaperLook::getLabelFont (Label& l) { return l.getFont(); }
void PaperLook::drawLabel (Graphics& g, Label& l)
{
    const bool inSlider = dynamic_cast<Slider*> (l.getParentComponent()) != nullptr;
    if (inSlider) box (g, l.getLocalBounds(), l.isMouseOver() ? Colours::white : paperCol, l.isBeingEdited() ? blue : ink);
    if (l.isBeingEdited()) return;
    g.setColour (ink); g.setFont (inSlider ? mono (l.getHeight() > 32 ? 22.0f : 17.0f) : l.getFont()); g.drawText (l.getText(), l.getLocalBounds().reduced (3, 0), l.getJustificationType(), false);
}
void PaperLook::drawComboBox (Graphics& g, int w, int h, bool down, int, int, int, int, ComboBox& c)
{
    box (g, { 0, 0, w, h }, down || c.isMouseOver (true) ? Colours::white : paperCol, c.hasKeyboardFocus (true) ? blue : ink);
    g.setColour (ink); for (int i = 0; i < 5; ++i) g.fillRect (w - 25 + i * 2, h / 2 - 5 + i * 2, 18 - i * 4, 2);
}
Font PaperLook::getComboBoxFont (ComboBox&) { return mono (18.0f); }
Font PaperLook::getPopupMenuFont() { return mono (18.0f); }
void PaperLook::positionComboBoxText (ComboBox& c, Label& l) { l.setBounds (8, 2, c.getWidth() - 36, c.getHeight() - 4); l.setFont (mono (18.0f)); }
void PaperLook::drawToggleButton (Graphics& g, ToggleButton& b, bool over, bool)
{
    const int h = b.getHeight(); Rectangle<int> r (2, h / 2 - 10, 20, 20);
    box (g, r, over ? Colours::white : paperCol, b.hasKeyboardFocus (false) ? blue : ink);
    if (b.getToggleState())
    {
        g.setColour (red); const int px[] { 5, 7, 9, 11, 13, 15, 17, 19 }, py[] { 9, 11, 13, 11, 8, 5, 2, -1 };
        for (int i = 0; i < 8; ++i) g.fillRect (r.getX() + px[i] - 1, r.getY() + py[i], 3, 5);
    }
    g.setColour (ink); g.setFont (mono (17.0f)); g.drawText (b.getButtonText(), 30, 0, b.getWidth() - 30, h, Justification::centredLeft, false);
}
void PaperLook::drawTooltip (Graphics& g, const String& t, int w, int h)
{
    box (g, { 0, 0, w, h }, Colour (0xfffff6c4), ink); g.setColour (ink); g.setFont (mono (14.0f, false)); g.drawFittedText (t, 8, 4, w - 16, h - 8, Justification::centredLeft, 6);
}

//============================================================================== hoja
void TrollCanvas::Paper::paint (Graphics& g)
{
    g.setImageResamplingQuality (Graphics::lowResamplingQuality);
    const int h = getHeight();
    g.setTiledImageFill (load ("paper_grid_tile_png"), 0, 0, 1.0f); g.fillAll();
    g.setColour (red); g.fillRect (56, 0, 2, h);
    const auto hole = load ("paper_hole_png"); for (int y = 38; y < h - 30; y += 96) sprite (g, hole, 14, y, 26, 26);
    box (g, getLocalBounds(), Colours::transparentBlack, ink, 3);
    sprite (g, load ("folded_corner_png"), W - 40, 0, 40, 40);

    sprite (g, load ("plane_png"), 92, 14, 72, 72); sprite (g, load ("star_blue_png"), 214, 8, 44, 44);
    sprite (g, load ("logo_png"), 286, 4, 430, 91);
    sprite (g, load ("star_red_png"), 76, 196, 44, 44); sprite (g, load ("star_blue_png"), 926, 206, 44, 44);
    sprite (g, load ("pencil_png"), 912, 494, 50, 50);

    auto text = [&g] (const String& t, int x, int y, int w, float size, Colour c, Justification j = Justification::centredLeft) { g.setColour (c); g.setFont (mono (size)); g.drawText (t, x, y, w, 22, j, false); };
    text ("Key", 76, 98, 90, 17, ink); text ("Scale", 176, 98, 120, 17, ink); text ("Input Type", 336, 98, 120, 17, ink); text ("Preset", 474, 98, 120, 17, ink);
    auto rule = [&g] (int x, int y, int w, int hh) { g.setColour (ink); g.fillRect (x, y, w, hh); };
    rule (72, 170, 900, 2); rule (72, 364, 900, 2); rule (520, 186, 2, 104); rule (398, 382, 2, 168); rule (686, 382, 2, 168);
    text ("Detected Note", 134, 180, 180, 17, ink); text ("Target", 372, 180, 120, 17, blue); text ("Cents", 556, 180, 120, 17, ink);
    text ("Speed", 86, 376, 140, 22, ink, Justification::centred); text ("Humanize", 241, 376, 140, 22, ink, Justification::centred);
    pixelText (g, "Vibrato", { 410, 370, 266, 34 }, 32, 2, red, Justification::centred);
    for (const auto& f : owner.fields) if (! f.slider->isRotary() && (! f.inAdvanced || owner.advanced)) text (f.label, f.slider->getX() + 8, f.slider->getY() - 20, 230, 16, ink);
    if (owner.advanced) text ("Quality / Latency", 710, 612, 240, 16, ink);
}

//============================================================================== mascota
void TrollCanvas::Face::paint (Graphics& g)
{
    g.setImageResamplingQuality (Graphics::lowResamplingQuality); g.setOpacity (1.0f);
    g.drawImage (owner.atlas, 0, 0, getWidth(), getHeight(), owner.mascot.frame() * 96, (int) owner.mascot.mood() * 96, 96, 96);
}
void TrollCanvas::Face::mouseDown (const MouseEvent&) { owner.mascot.click (owner.proc.value (ids::voidMode) > 0.5f); }

//============================================================================== nota y cents
void TrollCanvas::Pitch::paint (Graphics& g)
{
    g.setImageResamplingQuality (Graphics::lowResamplingQuality);
    const auto& o = owner; const bool on = o.voiced || o.hold > 0;
    pixelText (g, on ? noteName (o.detected) : String ("--"), { 60, 20, 220, 84 }, 88, 4, on ? ink : grey, Justification::centredLeft);
    pixelText (g, on && o.target >= 0 ? noteName (o.target) : String ("--"), { 300, 34, 130, 54 }, 52, 3, on ? blue : grey, Justification::centredLeft);
    pixelText (g, on ? (o.cents >= 0 ? "+" : "") + String (o.cents, 1) + " ct" : String ("N/A"), { 590, 0, 220, 40 }, 38, 2, on ? ink : grey, Justification::centred);
    g.setColour (on ? blue : grey); g.setFont (mono (15)); g.drawText (o.voiced ? "VOZ" : "SIN VOZ", 484, 28, 90, 18, Justification::centredLeft, false);
    if (o.clipping) { g.setColour (red); g.drawText ("SATURA!", 484, 46, 90, 18, Justification::centredLeft, false); }

    const Rectangle<int> m (490, 68, 340, 28); box (g, m, paperCol, ink); const int mid = m.getCentreX();
    if (on)
    {
        const int len = roundToInt (jlimit (-50.0f, 50.0f, o.cents) * 3.3f); const Rectangle<int> bar (jmin (mid, mid + len), m.getY() + 3, jmax (3, std::abs (len)), m.getHeight() - 6);
        const Colour c = std::abs (o.cents) < 10 ? blue : red; g.setColour (c.withAlpha (0.2f)); g.fillRect (bar); hatch (g, bar, c, 6);
    }
    g.setColour (ink); for (int i = -5; i <= 5; ++i) g.fillRect (mid - 1 + i * 33, m.getBottom() - (i == 0 ? 28 : 8), 2, i == 0 ? 28 : 8);
    g.setFont (mono (14)); g.drawText ("-50", m.getX() - 20, 98, 50, 16, Justification::centred, false); g.drawText ("0", mid - 25, 98, 50, 16, Justification::centred, false); g.drawText ("+50", m.getRight() - 30, 98, 50, 16, Justification::centred, false);
}
void TrollCanvas::Note::paintButton (Graphics& g, bool over, bool down)
{
    const bool allowed = (owner.mask >> pc) & 1, on = owner.voiced || owner.hold > 0, det = on && owner.detected % 12 == pc, tgt = on && owner.target >= 0 && owner.target % 12 == pc;
    auto r = getLocalBounds();
    box (g, r, tgt ? blue : allowed ? (over ? Colours::white : pale) : (over ? Colours::white : paperCol), det ? red : allowed ? blue : grey, det ? 4 : 2);
    if (tgt) hatch (g, r.reduced (det ? 4 : 2), Colours::white.withAlpha (0.18f), 7);
    if (! allowed) { g.setColour (grey); g.drawLine (8.0f, (float) getHeight() - 8.0f, 20.0f, (float) getHeight() - 8.0f, 2.0f); }
    g.setColour (tgt ? Colours::white : allowed ? ink : grey); g.setFont (mono (20)); g.drawText (getName(), r.translated (0, down ? 1 : 0), Justification::centred, false);
    if (hasKeyboardFocus (false)) { g.setColour (red); g.drawRect (r.reduced (5), 1); }
}
void TrollCanvas::Bar::paintButton (Graphics& g, bool over, bool)
{
    box (g, getLocalBounds(), over ? Colours::white : paperCol, hasKeyboardFocus (false) ? blue : ink); g.setColour (ink);
    for (int i = 0; i < 6; ++i) if (owner.advanced) g.fillRect (14 + i * 2, 10 + i * 2, 22 - i * 4, 2); else g.fillRect (16 + i * 2, 5 + i * 2, 2, 22 - i * 4);
    g.setFont (mono (18)); g.drawText ("Advanced", 46, 0, 200, getHeight(), Justification::centredLeft, false);
    g.setFont (mono (14)); g.setColour (blue);
    const double sr = owner.proc.getSampleRate() > 0 ? owner.proc.getSampleRate() : 44100.0;
    g.drawText ("Latencia " + String (1000.0 * owner.proc.getLatencySamples() / sr, 1) + " ms", 0, 0, getWidth() - 16, getHeight(), Justification::centredRight, false);
}

//============================================================================== canvas
TrollCanvas::TrollCanvas (TrollProcessor& pr) : proc (pr), atlas (load ("animation_atlas_png"))
{
    setLookAndFeel (&look); addAndMakeVisible (paper); addAndMakeVisible (pitch); addAndMakeVisible (face);
    pitch.setBounds (72, 180, 860, 118); face.setBounds (806, 6, 128, 128); face.setTooltip ("Haceme clic");

    addCombo (key, noteNames(), { 72, 120, 90, 36 }, "Nota base de la escala"); addCombo (scale, { "Major", "Minor", "Chromatic", "Custom" }, { 172, 120, 150, 36 }, "Escala. Chromatic permite las 12 notas");
    addCombo (input, { "Auto", "Low", "Mid", "High" }, { 332, 120, 128, 36 }, "Rango de tu voz. Auto 70-1000 Hz, Low 60-350, Mid 100-600, High 180-1000. Ajustarlo evita errores de octava");
    StringArray names; for (const auto& p : presets()) names.add (p.name);
    addCombo (preset, names, { 470, 120, 210, 36 }, "Puntos de partida. No cambian Key ni Scale"); preset.setTextWhenNothingSelected ("Propio");
    preset.onChange = [this] { if (preset.getSelectedItemIndex() >= 0) proc.applyPreset (preset.getSelectedItemIndex()); };
    addCombo (quality, { "Low Latency  5 ms", "High Quality 20 ms" }, { 710, 634, 246, 32 }, "Low Latency para cantar en vivo. High Quality para mezclar: escucha un poco mas adelante y sigue mejor los cambios");
    comboLinks.push_back (std::make_unique<APVTS::ComboBoxAttachment> (proc.state, ids::key, key)); comboLinks.push_back (std::make_unique<APVTS::ComboBoxAttachment> (proc.state, ids::scale, scale));
    comboLinks.push_back (std::make_unique<APVTS::ComboBoxAttachment> (proc.state, ids::inputType, input)); comboLinks.push_back (std::make_unique<APVTS::ComboBoxAttachment> (proc.state, ids::quality, quality));

    addToggle (bypass, "Bypass", ids::bypass, { 700, 122, 100, 32 }, "Apaga todo el efecto");
    for (int i = 0; i < 12; ++i) { auto* n = notes.add (new Note (*this, i)); addAndMakeVisible (n); n->setBounds (76 + i * 74, 308, 68, 42); n->setTooltip ("Clic: permitir o prohibir esta nota (pasa a Custom)"); }

    addField (ids::speed, "Speed", { 86, 402, 140, 142 }, 0, false, "Que tan rapido corrige. 0 ms = robot, 70 ms o mas = natural");
    addField (ids::humanize, "Humanize", { 241, 402, 140, 142 }, 0, false, "Deja vivas las variaciones de las notas largas");
    addField (ids::vibAmt, "Vibrato", { 410, 404, 266, 150 }, 1, false, "Vibrato agregado. En 0 solo afina");
    addField (ids::vibRate, "Rate", { 700, 404, 256, 32 }, 2, false, "Velocidad del vibrato"); addField (ids::vibDepth, "Depth", { 700, 466, 206, 32 }, 2, false, "Profundidad del vibrato con la perilla al 100 %");
    addAndMakeVisible (bar); bar.setBounds (72, 570, 900, 34); bar.onClick = [this] { setAdvanced (! advanced); };
    addField (ids::strength, "Correction Strength", { 72, 634, 300, 32 }, 2, true, "Cuanto corrige: 0 % nada, 100 % hasta la nota exacta");
    addField (ids::vibOnset, "Vibrato Onset", { 72, 696, 300, 32 }, 2, true, "Espera antes de que arranque el vibrato");
    addField (ids::vibRise, "Vibrato Rise", { 390, 696, 300, 32 }, 2, true, "Cuanto tarda el vibrato en llegar al maximo");
    addField (ids::reference, "Reference A4", { 390, 634, 300, 32 }, 2, true, "Afinacion general");
    addField (ids::output, "Output", { 700, 696, 256, 32 }, 2, true, "Volumen de salida");
    addToggle (voidMode, "Void Mode", ids::voidMode, { 82, 734, 150, 26 }, "Transformacion de la mascota con vibrato alto. Solo visual");
    addToggle (performance, "Performance (sin animaciones)", ids::performance, { 250, 734, 340, 26 }, "Mascota quieta");
    setAdvanced ((bool) proc.state.state.getProperty ("advancedOpen", false));
    refresh (0); lastTime = Time::getMillisecondCounterHiRes(); startTimerHz (24);
}
TrollCanvas::~TrollCanvas() { stopTimer(); setLookAndFeel (nullptr); }
void TrollCanvas::paint (Graphics& g) { g.fillAll (paperCol); }

Knob& TrollCanvas::addField (const char* id, const char* label, Rectangle<int> r, int style, bool adv, const char* tip)
{
    Field f { std::make_unique<Knob> (style == 1), nullptr, label, adv }; auto& s = *f.slider;
    if (style == 2) { s.setSliderStyle (Slider::LinearHorizontal); s.setTextBoxStyle (Slider::TextBoxRight, false, 82, 30); } else s.setTextBoxStyle (Slider::TextBoxBelow, false, 90, 28);
    s.setBounds (r); s.setTooltip (String (tip) + ". Doble clic: valor original. Clic en el numero: escribirlo. Ctrl: ajuste fino"); s.setTitle (label);
    addChildComponent (s); s.setVisible (! adv);
    f.link = std::make_unique<APVTS::SliderAttachment> (proc.state, id, s);
    fields.push_back (std::move (f)); return s;
}
void TrollCanvas::addCombo (ComboBox& c, StringArray items, Rectangle<int> r, const char* tip) { c.addItemList (items, 1); c.setBounds (r); c.setTooltip (tip); c.setMouseClickGrabsKeyboardFocus (false); addAndMakeVisible (c); }
void TrollCanvas::addToggle (ToggleButton& b, const char* text, const char* id, Rectangle<int> r, const char* tip)
{
    b.setButtonText (text); b.setBounds (r); b.setTooltip (tip); b.setMouseClickGrabsKeyboardFocus (false); addAndMakeVisible (b);
    buttonLinks.push_back (std::make_unique<APVTS::ButtonAttachment> (proc.state, id, b));
}
void TrollCanvas::setAdvanced (bool open)
{
    advanced = open; proc.state.state.setProperty ("advancedOpen", open, nullptr);
    for (auto& f : fields) if (f.inAdvanced) f.slider->setVisible (open);
    quality.setVisible (open); voidMode.setVisible (open); performance.setVisible (open);
    setSize (W, open ? openH : closedH); paper.setBounds (getLocalBounds()); paper.repaint(); bar.repaint();
    if (onHeight) onHeight();
}
void TrollCanvas::toggleNote (int pc)
{
    const int next = proc.activeMask() ^ (1 << pc); if (next == 0) return;      // siempre queda al menos una
    proc.set (ids::noteMask, (float) next); if ((int) proc.value (ids::scale) != scaleCustom) proc.set (ids::scale, (float) scaleCustom);
    refresh (0);
}
void TrollCanvas::timerCallback() { const double now = Time::getMillisecondCounterHiRes(), dt = jlimit (0.0, 0.5, (now - lastTime) * 0.001); lastTime = now; refresh (dt); }

void TrollCanvas::refresh (double dt)
{
    auto& t = proc.engine.telemetry; const int oldMask = mask, oldDet = detected, oldTarget = target; const bool oldOn = voiced || hold > 0, oldVoiced = voiced; const float oldCents = cents; const bool oldClip = clipping;
    const float top = proc.peak.exchange (0.0f); const bool off = proc.value (ids::bypass) > 0.5f;
    voiced = t.voiced && ! off; mask = proc.activeMask(); clipping = top > 1.0f || (dt < 0.02 && clipping);
    float shift = 0;
    if (voiced) { midi = t.midiIn; detected = roundToInt (midi); cents = (midi - (float) detected) * 100.0f; target = t.target; hold = 0.25f; shift = (t.midiOut - midi) * 100.0f; }
    else hold = jmax (0.0f, hold - (float) dt);
    const bool on = voiced || hold > 0;
    if (on != oldOn || voiced != oldVoiced || clipping != oldClip || (on && (detected != oldDet || target != oldTarget || std::abs (cents - oldCents) > 0.05f))) pitch.repaint();
    if (mask != oldMask || on != oldOn || detected != oldDet || target != oldTarget) for (auto* n : notes) n->repaint();
    if (const int i = proc.currentPreset(); i != preset.getSelectedItemIndex()) preset.setSelectedItemIndex (i, dontSendNotification);

    faceClock += dt;
    if (faceClock >= 0.08)       // 12 cuadros por segundo como mucho
    {
        MascotLogic::Input in; in.performance = proc.value (ids::performance) > 0.5f; in.bypass = off; in.clip = clipping; in.voiced = voiced; in.signal = t.level > 0.003f;
        in.voidOn = proc.value (ids::voidMode) > 0.5f; in.amount = proc.value (ids::vibAmt) * 0.01f; in.depth = proc.value (ids::vibDepth); in.speed = proc.value (ids::speed);
        in.shift = shift; in.error = target >= 0 ? (midi - (float) target) * 100.0f : 0.0f;
        mascot.update (faceClock, in); faceClock = 0;
        if (const std::pair now { (int) mascot.mood(), mascot.frame() }; now != shownFace) { shownFace = now; face.repaint(); }
    }
    static_cast<void> (oldVoiced);
    if (dt > 0) if (const int l = proc.getLatencySamples(); bar.getProperties()["lat"] != var (l)) { bar.getProperties().set ("lat", l); bar.repaint(); }
}

//============================================================================== editor
TrollEditor::TrollEditor (TrollProcessor& p) : AudioProcessorEditor (p), canvas (p)
{
    addAndMakeVisible (canvas); setResizable (true, true);
    canvas.onHeight = [this] { applyHeight (true); };
    applyHeight (false);
}
void TrollEditor::applyHeight (bool keepWidth)
{
    const double ratio = (double) TrollCanvas::W / canvas.getHeight();
    if (auto* c = getConstrainer()) { c->setSizeLimits (760, roundToInt (760 / ratio), 2000, roundToInt (2000 / ratio)); c->setFixedAspectRatio (ratio); }
    const int w = keepWidth ? getWidth() : 1000; setSize (w, roundToInt (w / ratio)); resized();
}
void TrollEditor::resized() { canvas.setTransform (AffineTransform::scale ((float) getWidth() / (float) TrollCanvas::W, (float) getHeight() / (float) canvas.getHeight())); }
