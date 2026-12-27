#include "PluginEditor.h"
#include "BinaryData.h"
using namespace juce;

namespace
{
    const Colour aquaCol (0xffa8e4de), teal (0xff007d84), deepCol (0xff00474d), creamCol (0xfffff3d6), orange (0xffe8781e), gold (0xffffbf36), ink (0xff102c31), brown (0xffa8480c);
    enum Icon { iLive, iFile, iAnalyze, iPause, iReset, iHold, iCopy, iKey, iTempo, iCamelot, iRelative, iChord, iMeter, iChroma, iGear, iPerf, iExport, iTap, iWarning, iHelp };
    Font face (float h) { return Font (FontOptions ("Bahnschrift", h, Font::bold)); }
    Image load (const char* name) { int n = 0; const char* d = BinaryData::getNamedResource (name, n); return ImageFileFormat::loadFrom (d, (size_t) n); }
    void label (Graphics& g, const String& t, Rectangle<int> r, float h, Colour c, Justification j = Justification::centredLeft) { g.setColour (c); g.setFont (face (h)); g.drawText (t, r, j, false); }

    // Letras grandes tipo cartel: se dibujan chicas sin suavizado, con borde y sombra, y se agrandan.
    void chunky (Graphics& g, const String& t, Rectangle<int> area, float height, int px, Colour c)
    {
        const int w = area.getWidth() / px, h = area.getHeight() / px; Font f (FontOptions ("Arial Black", height / (float) px, Font::plain));
        const float need = GlyphArrangement::getStringWidth (f, t); if (need > (float) w - 6) f.setHorizontalScale (jmax (0.6f, ((float) w - 6) / need));
        Image m (Image::ARGB, w, h, true, SoftwareImageType()), out (Image::ARGB, w, h, true, SoftwareImageType()); { Graphics s (m); s.setColour (Colours::white); s.setFont (f); s.drawText (t, 0, 0, w, h, Justification::centred, false); }
        const Image::BitmapData a (m, Image::BitmapData::readOnly); Image::BitmapData o (out, Image::BitmapData::writeOnly);
        auto solid = [&] (int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && a.getPixelColour (x, y).getAlpha() > 110; };
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x)
        {
            if (solid (x, y)) { o.setPixelColour (x, y, ! solid (x, y - 1) ? c.brighter (0.5f) : c); continue; }
            bool edge = false; for (int dy = -2; dy <= 1 && ! edge; ++dy) for (int dx = -1; dx <= 1 && ! edge; ++dx) edge = solid (x + dx, y + dy);
            if (edge) o.setPixelColour (x, y, solid (x, y - 1) ? brown : ink);
        }
        g.setImageResamplingQuality (Graphics::lowResamplingQuality); g.setOpacity (1.0f); g.drawImage (out, area.getX(), area.getY(), w * px, h * px, 0, 0, w, h);
    }
    // Agranda una imagen del kit sin deformar el borde.
    void nine (Graphics& g, const Image& im, Rectangle<int> r, int m, int k)
    {
        const int w = im.getWidth(), h = im.getHeight(), sx[] { 0, m, w - m, w }, sy[] { 0, m, h - m, h }, dx[] { r.getX(), r.getX() + m * k, r.getRight() - m * k, r.getRight() }, dy[] { r.getY(), r.getY() + m * k, r.getBottom() - m * k, r.getBottom() };
        g.setImageResamplingQuality (Graphics::lowResamplingQuality); g.setOpacity (1.0f);
        for (int y = 0; y < 3; ++y) for (int x = 0; x < 3; ++x) g.drawImage (im, dx[x], dy[y], dx[x + 1] - dx[x], dy[y + 1] - dy[y], sx[x], sy[y], sx[x + 1] - sx[x], sy[y + 1] - sy[y]);
    }
    void box (Graphics& g, Rectangle<int> r, Colour fill, Colour line, int t = 2) { g.setColour (line); g.fillRect (r.reduced (t, 0)); g.fillRect (r.reduced (0, t)); g.setColour (fill); g.fillRect (r.reduced (t)); }
    String big (int key) { return keyName (key).replace ("major", "MAJOR").replace ("minor", "MINOR"); }      // Bb, no BB
    String db (float v) { return v <= -99 ? String ("-inf") : String (v, 1); }
}

//============================================================================== look
TvLook::TvLook() : knob (load ("knob_atlas_png"))
{
    setColour (PopupMenu::backgroundColourId, creamCol); setColour (PopupMenu::textColourId, ink); setColour (PopupMenu::highlightedBackgroundColourId, gold); setColour (PopupMenu::highlightedTextColourId, ink);
    setColour (ComboBox::textColourId, ink); setColour (Label::textColourId, ink); setColour (Label::textWhenEditingColourId, ink); setColour (TextEditor::textColourId, ink); setColour (TextEditor::backgroundColourId, Colours::white);
    setColour (TextEditor::highlightColourId, gold); setColour (TextEditor::highlightedTextColourId, ink); setColour (CaretComponent::caretColourId, orange); setColour (TextEditor::focusedOutlineColourId, orange);
    setColour (Slider::textBoxTextColourId, ink); setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
}
void TvLook::drawRotarySlider (Graphics& g, int, int, int, int, float pos, float, float, Slider& s)
{
    const int f = jlimit (0, 30, roundToInt (pos * 30.0f)), n = jmin (s.getWidth(), s.getHeight()); g.setImageResamplingQuality (Graphics::lowResamplingQuality); g.setOpacity (1.0f);
    g.drawImage (knob, 0, 0, n, n, (f % 8) * 32, (f / 8) * 32, 32, 32); if (s.hasKeyboardFocus (false)) { g.setColour (gold); g.drawRect (0, 0, n, n, 2); }
}
void TvLook::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider& s)
{
    const int cy = y + h / 2, p = roundToInt (pos); box (g, { x, cy - 5, w, 10 }, deepCol, ink); g.setColour (orange); g.fillRect (x + 2, cy - 3, jmax (0, p - x - 2), 6);
    box (g, { p - 7, cy - 12, 14, 24 }, s.isMouseOverOrDragging() || s.hasKeyboardFocus (true) ? gold : creamCol, ink);
}
Slider::SliderLayout TvLook::getSliderLayout (Slider& s) { auto r = s.getLocalBounds(); if (s.isRotary()) return { r, {} }; const auto t = r.removeFromRight (92); return { r.reduced (10, 0), t }; }
void TvLook::drawLabel (Graphics& g, Label& l)
{
    const bool inSlider = dynamic_cast<Slider*> (l.getParentComponent()) != nullptr;
    if (inSlider) box (g, l.getLocalBounds(), Colours::white, l.isBeingEdited() ? orange : ink);
    if (! l.isBeingEdited()) label (g, l.getText(), l.getLocalBounds().reduced (4, 0), 17, ink, inSlider ? Justification::centred : Justification::centredLeft);
}
void TvLook::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& c) { box (g, { 0, 0, w, h }, Colours::white, c.hasKeyboardFocus (true) ? orange : ink); g.setColour (ink); for (int i = 0; i < 5; ++i) g.fillRect (w - 25 + i * 2, h / 2 - 5 + i * 2, 18 - i * 4, 2); }
Font TvLook::getComboBoxFont (ComboBox&) { return face (17); }
Font TvLook::getPopupMenuFont() { return face (17); }
void TvLook::positionComboBoxText (ComboBox& c, Label& l) { l.setBounds (6, 2, c.getWidth() - 34, c.getHeight() - 4); }
void TvLook::drawToggleButton (Graphics& g, ToggleButton& b, bool over, bool)
{
    const Rectangle<int> r (2, b.getHeight() / 2 - 11, 22, 22); box (g, r, over ? creamCol : Colours::white, b.hasKeyboardFocus (false) ? orange : ink); if (b.getToggleState()) { g.setColour (orange); g.fillRect (r.reduced (5)); }
    label (g, b.getButtonText(), { 32, 0, b.getWidth() - 32, b.getHeight() }, 17, ink);
}
void TvLook::drawTooltip (Graphics& g, const String& t, int w, int h) { box (g, { 0, 0, w, h }, creamCol, ink); g.setColour (ink); g.setFont (face (14)); g.drawFittedText (t, 8, 4, w - 16, h - 8, Justification::centredLeft, 6); }

//============================================================================== botones
void QmeeCanvas::Tool::paintButton (Graphics& g, bool over, bool down)
{
    auto b = getLocalBounds(); const float dim = isEnabled() ? 1.0f : 0.45f;
    nine (g, owner.btn[down ? 2 : lit ? 3 : over ? 1 : 0], b, 5, small ? 1 : 2);
    if (hot && ! down) { g.setColour (over ? orange.brighter (0.25f) : orange); g.fillRect (b.reduced (4).withTrimmedBottom (4)); }
    if (hasKeyboardFocus (false)) { g.setColour (orange); g.drawRect (b.reduced (small ? 3 : 5), 2); }
    b = b.withTrimmedBottom (small ? 2 : 4).translated (0, down ? 2 : 0); const String t = getName(); const float size = small ? 16.0f : 19.0f; const int tw = t.isEmpty() ? 0 : (int) GlyphArrangement::getStringWidth (face (size), t) + 2, iw = icon >= 0 ? 24 : 0, gap = tw > 0 && iw > 0 ? 6 : 0;
    int x = b.getX() + (b.getWidth() - tw - iw - gap) / 2; g.setOpacity (dim); if (icon >= 0) owner.icon (g, icon, x, b.getCentreY() - 12, 24); x += iw + gap;
    if (text2.isNotEmpty()) { label (g, t, b.reduced (9, 0), size, ink); label (g, text2, b.reduced (9, 0), 13, ink.withAlpha (0.75f), Justification::centredRight); }
    else label (g, t, { x, b.getY(), tw + 4, b.getHeight() }, size, ink.withMultipliedAlpha (dim));
}

//============================================================================== canvas
QmeeCanvas::QmeeCanvas (QmeeProcessor& p)
    : proc (p), atlas (load ("animation_atlas_png")), tv (load ("tv_frame_png")), word (load ("wordmark_png")), icons (load ("icons_png")), scan (load ("crt_scanlines_png")), tile (load ("teal_dither_png")),
      cream (load ("panel_cream_png")), aqua (load ("panel_aqua_png")), deep (load ("panel_deep_png")),
      live (*this, "LIVE", iLive), file (*this, "FILE", iFile), analyze (*this, "PAUSE", iPause), hold (*this, "HOLD", iHold), reset (*this, "RESET", iReset), copy (*this, "COPY", iCopy), gear (*this, "", iGear),
      tapButton (*this, "TAP", iTap), closeButton (*this, "CERRAR", -1), json (*this, "EXPORT JSON", iExport), csv (*this, "EXPORT CSV", iExport)
{
    setLookAndFeel (&look); setOpaque (true); const char* const states[] { "button_normal_png", "button_hover_png", "button_pressed_png", "button_selected_png", "button_focus_png" }; for (int i = 0; i < 5; ++i) btn[i] = load (states[i]);
    auto pane = [this] (Pane& c, auto draw, const char* tip) { c.draw = draw; if (tip != nullptr) c.setTooltip (tip); addAndMakeVisible (c); };
    pane (screen, [this] (G& g, Rectangle<int> b) { drawTv (g, b); }, nullptr); screen.click = [this] { mascot.trigger (Mood::click); };
    pane (keyCard, [this] (G& g, Rectangle<int> b) { drawCard (g, b, true); }, "Tonalidad del audio. El score es cuanto se parecen las notas que suenan al perfil de esa escala (0 a 1), no un porcentaje de certeza");
    pane (tempoCard, [this] (G& g, Rectangle<int> b) { drawCard (g, b, false); }, "BPM medido del audio, no el del proyecto. El score es que tan regular es el pulso (0 a 1), no un porcentaje de certeza");
    auto small = [this] (bool cam) { return [this, cam] (G& g, Rectangle<int> b)
    {
        panel (g, b, cream); icon (g, cam ? iCamelot : iRelative, 14, b.getCentreY() - 16, 32); label (g, cam ? "CAMELOT" : "RELATIVE", b.withTrimmedLeft (56), 20, ink); const bool known = s.key >= 0;
        const auto v = b.reduced (0, 9).removeFromRight (cam ? 118 : 178).translated (-14, 0); box (g, v, known ? gold : creamCol.darker (0.08f), ink, 3); label (g, cam ? camelot (s.key) : known ? big (relativeKey (s.key)) : String ("--"), v, cam ? 28.0f : 24.0f, ink, Justification::centred);
    }; };
    pane (camelotCard, small (true), "Codigo Camelot de la tonalidad mostrada, para mezclar en armonia"); pane (relativeCard, small (false), "Tonalidad relativa: usa las mismas notas");
    pane (status, [this] (G& g, Rectangle<int> b) { drawStatus (g, b); }, nullptr);
    pane (chroma, [this] (G& g, Rectangle<int> b) { drawChroma (g, b); }, "Cuanto suena cada nota, comparada con la que mas suena");
    pane (grid, [this] (G& g, Rectangle<int> b) { drawGrid (g, b); }, "Lineas doradas: pulsos calculados. Marcas naranjas: golpes que sonaron de verdad");
    pane (footer, [this] (G& g, Rectangle<int> b) { drawFooter (g, b); }, "Acorde mayor o menor que suena ahora (N.C. = ninguno claro) y los anteriores. METER queda en UNKNOWN si no hay acentos claros");

    auto tool = [this] (Tool& t, const char* tip, std::function<void()> f) { t.setTooltip (tip); t.onClick = std::move (f); addAndMakeVisible (t); };
    tool (live, "Escuchar lo que pasa por el mixer", [this] { proc.set (ids::source, 0); mascot.trigger (Mood::tvScan); refresh (0); });
    tool (file, "Analizar un archivo de audio. Tambien podes soltarlo sobre la ventana", [this] { if (proc.fileState() == FileState::done && ! proc.on (ids::source)) { proc.set (ids::source, 1); mascot.trigger (Mood::tvScan); refresh (0); } else chooseFile(); });
    tool (analyze, "Pausar o seguir analizando. El audio nunca se corta", [this] { if (proc.fileState() == FileState::running) proc.cancelFile(); else proc.set (ids::analyze, proc.on (ids::analyze) ? 0.0f : 1.0f); refresh (0); });
    tool (hold, "Congela los resultados en pantalla. El audio sigue pasando", [this] { proc.set (ids::hold, proc.on (ids::hold) ? 0.0f : 1.0f); refresh (0); });
    tool (reset, "Borra los resultados y arranca de cero", [this] { proc.resetAnalysis(); mascot.trigger (Mood::reset); refresh (0); });
    tool (copy, "Copia tonalidad, Camelot y BPM", [this] { SystemClipboard::copyTextToClipboard (proc.copyText()); copied = 1.6; refresh (0); });
    tool (gear, "Ajustes y exportar", [this] { openSettings (! settingsOpen); }); gear.setTitle ("Ajustes");
    tool (tapButton, "Toca 4 veces o mas al ritmo para poner el BPM a mano", [this] { proc.tap (Time::getMillisecondCounterHiRes()); mascot.trigger (Mood::tapTempo); refresh (0); });
    for (int i = 0; i < 3; ++i)
    {
        auto* k = keyChips.add (new Tool (*this, "", -1)); tool (*k, i == 0 ? "La tonalidad detectada" : "Otra posible. Clic para elegirla", [this, i] { clickKey (i); }); k->small = true;
        auto* t = tempoChips.add (new Tool (*this, "", -1)); tool (*t, i == 0 ? "El BPM detectado" : "Otra lectura posible. Clic para elegirla", [this, i] { clickTempo (i); }); t->small = true;
    }
    tapButton.small = true;
    for (auto [d, id, tip] : { std::tuple (&historyDial, ids::history, "HISTORY: cuantos segundos de audio usa. Menos reacciona antes, mas es mas firme"), std::tuple (&sensitivityDial, ids::sensitivity, "SENSITIVITY: mas alto opina con menos evidencia, mas bajo prefiere decir UNKNOWN") })
    { d->setSliderStyle (Slider::RotaryVerticalDrag); d->setTextBoxStyle (Slider::NoTextBox, false, 0, 0); d->setPopupDisplayEnabled (true, true, this); d->setMouseClickGrabsKeyboardFocus (false); d->setTooltip (tip); d->setTitle (id); addAndMakeVisible (*d); }
    historyLink = std::make_unique<APVTS::SliderAttachment> (proc.state, ids::history, historyDial); sensitivityLink = std::make_unique<APVTS::SliderAttachment> (proc.state, ids::sensitivity, sensitivityDial);

    // hoja de ajustes
    pane (sheet, [this] (G& g, Rectangle<int> b)
    {
        panel (g, b, cream); label (g, "AJUSTES", { 24, 14, 200, 30 }, 26, orange); for (const auto& f : fields) label (g, f.label, { 24, f.slider->getY(), 130, 32 }, 17, ink); label (g, "Tempo", { 24, pref.getY(), 130, 32 }, 17, ink);
        label (g, "QUE MIERDA ESTOY ESCUCHANDO? " + String (QMEE_VERSION), b.reduced (24, 14).removeFromTop (30), 14, teal, Justification::centredRight);
    }, nullptr);
    addField (ids::history, "History", "Segundos de audio que usa en LIVE. En FILE usa todo el archivo"); addField (ids::sensitivity, "Sensitivity", "Mas alto opina con menos evidencia");
    addField (ids::minBpm, "Min BPM", "BPM mas bajo que puede mostrar"); addField (ids::maxBpm, "Max BPM", "BPM mas alto que puede mostrar"); addField (ids::a4, "Reference A4", "Afinacion de referencia");
    pref.addItemList ({ "Auto", "Preferir la mitad", "Preferir el doble" }, 1); pref.setTooltip ("Que hacer cuando 71 y 142 son igual de posibles"); sheet.addAndMakeVisible (pref); prefLink = std::make_unique<APVTS::ComboBoxAttachment> (proc.state, ids::tempoPref, pref);
    addToggle (ids::showChroma, "Mostrar chroma", "Panel de notas"); addToggle (ids::showGrid, "Mostrar beat grid", "Panel de onda y pulsos"); addToggle (ids::mascot, "Mostrar a los pibes", "Personajes en la tele"); addToggle (ids::performance, "Performance (sin animar)", "Imagen quieta, gasta menos");
    auto inSheet = [this] (Tool& t, const char* tip, std::function<void()> f) { t.setTooltip (tip); t.onClick = std::move (f); sheet.addAndMakeVisible (t); };
    inSheet (json, "Guarda los resultados en un archivo JSON", [this] { exportFile (true); }); inSheet (csv, "Guarda los resultados en un archivo CSV", [this] { exportFile (false); }); inSheet (closeButton, "Volver", [this] { openSettings (false); });
    sheet.setVisible (false);

    setSize (1200, 680); layout(); refresh (0); lastTime = Time::getMillisecondCounterHiRes(); startTimerHz (24);
}
QmeeCanvas::~QmeeCanvas() { stopTimer(); setLookAndFeel (nullptr); }

void QmeeCanvas::addField (const char* id, const char* text, const char* tip)
{
    Field f { std::make_unique<Slider> (Slider::LinearHorizontal, Slider::TextBoxRight), nullptr, text }; f.slider->setTooltip (tip); f.slider->setTitle (text); f.slider->setMouseClickGrabsKeyboardFocus (false); sheet.addAndMakeVisible (*f.slider);
    f.link = std::make_unique<APVTS::SliderAttachment> (proc.state, id, *f.slider); fields.push_back (std::move (f));
}
void QmeeCanvas::addToggle (const char* id, const char* text, const char* tip)
{
    auto* b = toggles.add (new ToggleButton (text)); b->setTooltip (tip); b->setMouseClickGrabsKeyboardFocus (false); sheet.addAndMakeVisible (b); toggleLinks.push_back (std::make_unique<APVTS::ButtonAttachment> (proc.state, id, *b));
}
void QmeeCanvas::setCompact (bool c) { if (c == compact) return; compact = c; setSize (c ? 760 : 1200, c ? 480 : 680); layout(); repaint(); }
void QmeeCanvas::openSettings (bool o) { settingsOpen = o; sheet.setVisible (o); if (o) sheet.toFront (false); refresh (0); }

void QmeeCanvas::layout()
{
    const bool c = compact; const int x0 = c ? 10 : 440, right = c ? 750 : 1184, half = (right - x0 - 8) / 2, x1 = x0 + half + 8;
    int x = x0; const int y = c ? 8 : 18, h = c ? 40 : 46;
    for (auto [b, w] : { std::pair (&live, 98), std::pair (&file, 94), std::pair (&analyze, 134), std::pair (&hold, 102), std::pair (&reset, 106), std::pair (&copy, 104) }) { b->setBounds (x, y, w, h); x += w + (b == &file ? 14 : 8); }
    gear.setBounds (right - 48, y, 48, h);
    const int cy = c ? 54 : 72, ch = c ? 140 : 160; keyCard.setBounds (x0, cy, half, ch); tempoCard.setBounds (x1, cy, half, ch); tapButton.setBounds (x1 + half - 92, cy + 12, 80, 32);
    const int ay = cy + ch + 6, aw = (half - 12) / 3; for (int i = 0; i < 3; ++i) { keyChips[i]->setBounds (x0 + i * (aw + 6), ay, aw, 36); tempoChips[i]->setBounds (x1 + i * (aw + 6), ay, aw, 36); }
    const int sy = ay + 42, sh = c ? 50 : 60; camelotCard.setBounds (x0, sy, half, sh); relativeCard.setBounds (x1, sy, half, sh);
    status.setBounds (x0, sy + sh + 6, right - x0, c ? 32 : 44);
    screen.setVisible (! c); screen.setBounds (12, 8, 413, 384); historyDial.setVisible (! c); sensitivityDial.setVisible (! c);
    historyDial.setBounds (12 + 370 - 24, 8 + 178 - 24, 48, 48); sensitivityDial.setBounds (12 + 370 - 24, 8 + 236 - 24, 48, 48);
    const int left = c ? 10 : 16, full = right - left, py = status.getBottom() + (c ? 6 : 10), fh = c ? 32 : 44, ph = getHeight() - (c ? 8 : 14) - fh - 6 - py; const bool showA = proc.on (ids::showChroma), showB = proc.on (ids::showGrid); const int pw = showA && showB ? (full - 10) * (c ? 50 : 47) / 100 : full;
    chroma.setVisible (showA); grid.setVisible (showB); chroma.setBounds (left, py, pw, ph); grid.setBounds (showA ? left + pw + 10 : left, py, showA ? full - pw - 10 : full, ph);
    footer.setBounds (left, getHeight() - (c ? 8 : 14) - fh, full, fh);
    sheet.setBounds (getLocalBounds().withSizeKeepingCentre (700, 420)); int fy = 56; for (auto& f : fields) { f.slider->setBounds (150, fy, 526, 32); fy += 38; } pref.setBounds (160, fy, 516, 32); fy += 42;
    for (int i = 0; i < toggles.size(); ++i) toggles[i]->setBounds (24 + (i % 2) * 330, fy + (i / 2) * 32, 310, 30);
    json.setBounds (24, 364, 190, 42); csv.setBounds (224, 364, 180, 42); closeButton.setBounds (546, 364, 130, 42);
}

//============================================================================== dibujo
void QmeeCanvas::panel (Graphics& g, Rectangle<int> r, const Image& im) const { nine (g, im, r, 5, 2); }
void QmeeCanvas::icon (Graphics& g, int i, int x, int y, int size) const { g.setImageResamplingQuality (Graphics::lowResamplingQuality); g.drawImage (icons, x, y, size, size, (i % 5) * 24, (i / 5) * 24, 24, 24); }
void QmeeCanvas::paint (Graphics& g)
{
    g.fillAll (teal); g.setTiledImageFill (tile, 0, 0, 0.55f); g.fillAll(); g.setColour (ink); g.drawRect (getLocalBounds(), 4); g.setColour (aquaCol.withAlpha (0.5f)); g.drawRect (getLocalBounds().reduced (4), 1);
}
void QmeeCanvas::drawTv (Graphics& g, Rectangle<int> b)
{
    const float k = 1.6f; const auto view = Rectangle<float> (25 * k, 54 * k, 176 * k, 155 * k).toNearestInt(); const bool still = proc.on (ids::performance);
    {
        Graphics::ScopedSaveState save (g); g.reduceClipRegion (view.expanded (3)); g.fillAll (aquaCol); g.setImageResamplingQuality (Graphics::lowResamplingQuality);
        const bool people = proc.on (ids::mascot);
        if (people) g.drawImage (atlas, view.getX() + 13, view.getY(), 256, 256, mascot.frame() * 160, (int) mascot.mood() * 160, 160, 160);
        g.setImageResamplingQuality (Graphics::highResamplingQuality); const int w = people ? 180 : 262, h = w * word.getHeight() / word.getWidth();
        g.drawImage (word, view.getCentreX() - w / 2, people ? view.getBottom() - h - 4 : view.getCentreY() - h / 2, w, h, 0, 0, word.getWidth(), word.getHeight());
        if (! still) { g.setTiledImageFill (scan, 0, 0, 0.35f); g.fillRect (view); }
    }
    g.setImageResamplingQuality (Graphics::lowResamplingQuality); g.setOpacity (1.0f); g.drawImage (tv, b.getX(), b.getY(), b.getWidth(), b.getHeight(), 0, 0, tv.getWidth(), tv.getHeight());
}
void QmeeCanvas::drawCard (Graphics& g, Rectangle<int> b, bool key)
{
    panel (g, b, cream); icon (g, key ? iKey : iTempo, 14, 12, 32); label (g, key ? "KEY" : "TEMPO", { 54, 12, 120, 32 }, 25, ink);
    const bool known = key ? s.key >= 0 : s.bpm > 0, manual = key ? s.keyManual : s.tempoManual, saved = key ? s.keySaved : s.tempoSaved; String tag = manual ? (s.tap && ! key ? "MANUAL (TAP)" : "ELEGIDO A MANO") : saved ? "GUARDADO" : r.stale && known ? "ANTERIOR" : "";
    if (tag.isEmpty() && key && known && keySharp (s.key) != keyName (s.key)) tag = "= " + keySharp (s.key);
    if (key) label (g, tag, b.reduced (16, 12).removeFromTop (32), 16, manual || saved ? brown : teal, Justification::centredRight); else label (g, tag, { 148, 12, b.getWidth() - 246, 32 }, 14, brown, Justification::centred);
    const String text = ! known ? String ("UNKNOWN") : key ? big (s.key) : String (s.bpm, 1) + " BPM"; const int bottom = 40;
    chunky (g, text, { 12, 42, b.getWidth() - 24, b.getHeight() - bottom - 44 }, compact ? 62.0f : 78.0f, 2, known ? orange : Colour (0xff8aa5a2));
    const Level lv = manual ? Level::unknown : key ? r.keyLevel : r.tempoLevel; float score = lv == Level::unknown ? 0.0f : key ? r.keys[0].score : r.tempos[0].score;
    if (manual && key) for (const auto& c : r.keys) if (c.key == s.key) score = c.score;
    if (manual && ! key && ! s.tap) for (int i = 0; i < r.numTempos; ++i) if (std::abs (r.tempos[(size_t) i].bpm - s.bpm) < 0.05) score = r.tempos[(size_t) i].score; const int y = b.getHeight() - 38; static const char* const names[] { "SIN DATOS", "BAJO", "MEDIO", "ALTO" };
    label (g, "SCORE", { 16, y, 60, 26 }, 16, ink); for (int i = 0; i < 3; ++i) box (g, { 74 + i * 40, y + 5, 36, 16 }, (int) lv > i ? (lv == Level::high ? teal : lv == Level::medium ? gold : orange) : Colours::white, ink);
    label (g, (manual ? String ("A MANO") : String (names[(int) lv])) + (score <= 0 ? String() : "  " + String (score, 2)), { 204, y, b.getWidth() - 214, 26 }, 17, ink);
}
void QmeeCanvas::drawStatus (Graphics& g, Rectangle<int> b)
{
    nine (g, aqua, b, 5, 1); Colour c = ink; const String t = statusText (c); const float bpm = (float) proc.hostBpm.load(); String host = "HOST "; host << (bpm > 0 ? String (bpm, 1) + " BPM" : String ("--")); if (const int n = proc.hostNum; n > 0) host << "  " << n << "/" << proc.hostDen.load();
    const auto in = b.reduced (12, 0); if (proc.on (ids::source) && proc.fileState() == FileState::running) { const Rectangle<int> bar (in.getX(), b.getBottom() - 10, in.getWidth(), 6); box (g, bar, deepCol, ink, 1); g.setColour (gold); g.fillRect (bar.reduced (1).withWidth (roundToInt ((float) (bar.getWidth() - 2) * proc.fileProgress()))); }
    g.setColour (c); g.setFont (face (compact ? 15.0f : 17.0f)); g.drawText (t, in.withTrimmedRight (200), Justification::centredLeft, true); label (g, host, in, compact ? 14.0f : 16.0f, teal.darker (0.3f), Justification::centredRight);
}
void QmeeCanvas::drawChroma (Graphics& g, Rectangle<int> b)
{
    panel (g, b, aqua); if (! compact) { icon (g, iChroma, 14, 8, 24); label (g, "CHROMA", { 46, 8, 120, 24 }, 19, ink); if (r.tuningKnown) label (g, "Afinacion " + String (r.tuningCents >= 0 ? "+" : "") + String (roundToInt (r.tuningCents)) + " ct", b.reduced (16, 8).removeFromTop (24), 15, teal.darker (0.3f), Justification::centredRight); }
    const auto a = b.withTrimmedTop (compact ? 8 : 38).withTrimmedBottom (compact ? 24 : 32).reduced (16, 0); g.setColour (teal.withAlpha (0.35f)); for (int i = 0; i <= 4; ++i) g.fillRect (a.getX(), a.getBottom() - a.getHeight() * i / 4, a.getWidth(), 1);
    int top = -1; for (int i = 0; i < 12; ++i) if (r.chroma[(size_t) i] >= 0.999f) top = i;
    for (int i = 0; i < 12; ++i)
    {
        const int x = a.getX() + a.getWidth() * i / 12, w = a.getWidth() / 12, h = roundToInt (r.chroma[(size_t) i] * (float) a.getHeight()); if (h > 2) box (g, { x + 4, a.getBottom() - h, w - 8, h }, i == top ? gold : orange, ink);
        label (g, pitchNames()[i], { x - 4, a.getBottom() + 2, w + 8, 20 }, compact ? 14.0f : 17.0f, ink, Justification::centred);
    }
    g.setColour (ink); g.fillRect (a.getX(), a.getBottom(), a.getWidth(), 2);
}
void QmeeCanvas::drawGrid (Graphics& g, Rectangle<int> b)
{
    panel (g, b, aqua); if (! compact) { icon (g, iMeter, 14, 8, 24); label (g, "ONSET / BEAT GRID", { 46, 8, 220, 24 }, 19, ink); const int x = b.getWidth() - 196; g.setColour (gold); g.fillRect (x, 12, 4, 16); g.setColour (ink); g.drawRect (x - 1, 11, 6, 18, 1); label (g, "pulso", { x + 10, 8, 60, 24 }, 15, ink); box (g, { x + 74, 14, 10, 12 }, orange, ink, 1); label (g, "golpe real", { x + 90, 8, 100, 24 }, 15, ink); }
    const auto a = b.withTrimmedTop (compact ? 8 : 38).withTrimmedBottom (compact ? 24 : 32).reduced (14, 0); g.setColour (ink); g.fillRect (a.expanded (3)); g.setColour (deepCol); g.fillRect (a);
    if (r.viewFrames < 2) { label (g, "Todavia no hay audio", a, 17, aquaCol, Justification::centred); return; }
    const double span = Analysis::viewSize * r.frameSeconds, end = r.viewStart + r.viewFrames * r.frameSeconds, start = end - span; auto toX = [&] (double t) { return a.getX() + (t - start) / span * a.getWidth(); };
    Graphics::ScopedSaveState save (g); g.reduceClipRegion (a.withTrimmedBottom (-24)); const int mid = a.getCentreY() + 5; const float hh = (float) a.getHeight() * 0.42f; float top = 0.05f; for (int i = 0; i < r.viewFrames; ++i) top = jmax (top, r.waveMax[(size_t) i], -r.waveMin[(size_t) i]);
    g.setColour (aquaCol.withAlpha (0.85f));
    for (int px = 0; px < a.getWidth(); px += 2)
    {
        const int f0 = (int) std::floor ((start + span * px / a.getWidth() - r.viewStart) / r.frameSeconds), f1 = jmax (f0 + 1, (int) std::floor ((start + span * (px + 2) / a.getWidth() - r.viewStart) / r.frameSeconds)); float lo = 0, hi = 0; bool any = false;
        for (int f = f0; f < f1; ++f) if (isPositiveAndBelow (f, r.viewFrames)) { lo = jmin (lo, r.waveMin[(size_t) f]); hi = jmax (hi, r.waveMax[(size_t) f]); any = true; }
        if (any) { const int y0 = mid - roundToInt (hi / top * hh), y1 = mid - roundToInt (lo / top * hh); g.fillRect (a.getX() + px, y0, 2, jmax (1, y1 - y0)); }
    }
    // Pulsos: solo si el BPM mostrado sale del detector (mitad y doble incluidos).
    const double shownBpm = s.tempoSaved || s.tap ? 0.0 : s.bpm; const double ratio = r.bpm() > 0 ? shownBpm / r.bpm() : 0.0;
    if (ratio > 0 && (std::abs (ratio - 1) < 0.01 || std::abs (ratio - 0.5) < 0.01 || std::abs (ratio - 2) < 0.02))
    { const double p = 60.0 / shownBpm; g.setColour (gold); for (double t = r.beatPhase - std::floor ((r.beatPhase - start) / p) * p; t < end; t += p) if (t >= r.viewStart) g.fillRect (roundToInt (toX (t)) - 1, a.getY(), 3, a.getHeight()); }
    for (int i = 0; i < r.numOnsets; ++i) box (g, { roundToInt (toX (r.onsets[(size_t) i])) - 4, a.getY() + 3, 8, 12 }, orange, ink, 1);
    for (int t = (int) std::ceil (jmax (0.0, start)); t <= (int) end; ++t) { const int x = roundToInt (toX (t)); g.setColour (ink); g.fillRect (x, a.getBottom() + 3, 2, 4); if ((! compact || t % 2 == 0) && x > a.getX() + 14 && x < a.getRight() - 14) label (g, String (t) + "s", { x - 30, a.getBottom() + 6, 60, 18 }, 14, ink, Justification::centred); }
}
void QmeeCanvas::drawFooter (Graphics& g, Rectangle<int> b)
{
    nine (g, cream, b, 5, 1); const int h = b.getHeight(); const float f = compact ? 15.0f : 19.0f; int x = 12; if (! compact) { icon (g, iChord, x, h / 2 - 12, 24); x += 32; }
    label (g, "CHORD", { x, 0, 80, h }, f, ink); x += compact ? 56 : 72; const Rectangle<int> v (x, 5, compact ? 58 : 76, h - 10); box (g, v, r.chord >= 0 ? gold : Colours::white, ink); label (g, chordName (r.chord), v, f + 2, ink, Justification::centred); x = v.getRight() + 10;
    String past; for (int i = jmin (compact ? 3 : 7, r.numChords - 1); i >= (r.chord >= 0 ? 1 : 0) && i >= 0; --i) past << chordName (r.chords[(size_t) i].chord) << (i > (r.chord >= 0 ? 1 : 0) ? "  " : ""); label (g, past, { x, 0, compact ? 150 : 330, h }, f - 2, teal.darker (0.2f));
    const int mx = compact ? 330 : 580; label (g, "METER", { mx, 0, 80, h }, f, ink); const Rectangle<int> m (mx + (compact ? 54 : 70), 5, compact ? 96 : 118, h - 10); box (g, m, r.meter > 0 ? gold : Colours::white, ink); label (g, r.meter > 0 ? String (r.meter) + "/4" : String ("UNKNOWN"), m, f, ink, Justification::centred);
    label (g, "PEAK " + db (peakDb) + "   RMS " + db (rmsDb) + " dBFS", b.reduced (14, 0), f - 2, clipHold > 0 ? Colours::red.darker (0.3f) : ink, Justification::centredRight);
}
String QmeeCanvas::statusText (Colour& c) const
{
    if (copied > 0) return "Copiado: " + proc.copyText().upToFirstOccurrenceOf (" | Rel", false, false);
    if (proc.on (ids::source)) switch (proc.fileState())
    {
        case FileState::none: return "Solta un archivo de audio aca o toca FILE";
        case FileState::running: return "Analizando " + proc.fileMessage() + "  " + String (roundToInt (proc.fileProgress() * 100)) + " %";
        case FileState::cancelled: return "Cancelado. Toca FILE para elegir otro";
        case FileState::failed: c = Colour (0xffa01c10); return "Error: " + proc.fileMessage();
        case FileState::done: return proc.fileMessage() + "  (" + String (roundToInt (r.seconds)) + " s, completo)";
    }
    if (! proc.on (ids::analyze)) return "PAUSA: no analiza, el audio sigue pasando";
    if (proc.on (ids::hold)) return "HOLD: resultados congelados, el audio sigue pasando";
    if (clipHold > 0) { c = Colour (0xffa01c10); return "SATURA: la entrada pasa de 0 dBFS"; }
    if (! r.active) return s.key >= 0 || s.bpm > 0 ? "Sin senal: queda lo ultimo que escuche" : "Sin senal: dale play en FL";
    if (rmsDb < -45) return "Muy bajito: subi el volumen de la pista";
    const int sec = (int) jmin (r.seconds, (double) proc.value (ids::history)); if (r.keyLevel == Level::unknown && r.tempoLevel == Level::unknown) return "Escuchando... " + String (sec) + " s";
    if (r.halfDouble && r.numTempos > 1 && ! s.tap) return "Escuchando " + String (sec) + " s. Ojo: tambien puede ser " + String (std::abs (r.tempos[1].bpm - s.bpm) < 0.05 ? r.tempos[0].bpm : r.tempos[1].bpm, 1) + " BPM";
    if (r.keyLevel == Level::low) return "Escuchando " + String (sec) + " s. Key dudosa: mira las otras opciones";
    return "Escuchando los ultimos " + String (sec) + " s";
}

//============================================================================== actualizar
void QmeeCanvas::timerCallback() { const double now = Time::getMillisecondCounterHiRes(), dt = jlimit (0.0, 0.5, (now - lastTime) * 0.001); lastTime = now; refresh (dt); }
void QmeeCanvas::refresh (double dt)
{
    r = proc.getResult(); s = proc.shown (r); const float top = proc.peak.exchange (0.0f), now = Decibels::gainToDecibels (top, -100.0f); peakDb = jmax (now, peakDb - (float) dt * 20.0f); rmsDb = Decibels::gainToDecibels (proc.rms.load(), -100.0f);
    clipHold = top > 1.0f ? 1.5 : jmax (0.0, clipHold - dt); copied = jmax (0.0, copied - dt); const auto fs = proc.fileState(); const bool isFile = proc.on (ids::source), running = isFile && fs == FileState::running;
    if (const int want = (proc.on (ids::showChroma) ? 1 : 0) + (proc.on (ids::showGrid) ? 2 : 0); want != panels) { panels = want; layout(); repaint(); }

    auto setTool = [] (Tool& t, const String& name, int ic, bool lit, bool hot) { if (t.getName() != name || t.icon != ic || t.lit != lit || t.hot != hot) { t.setName (name); t.icon = ic; t.lit = lit; t.hot = hot; t.repaint(); } };
    setTool (live, "LIVE", iLive, ! isFile, false); setTool (file, "FILE", iFile, isFile, false); const bool an = proc.on (ids::analyze); setTool (analyze, running ? "CANCEL" : an ? "PAUSE" : "ANALYZE", running ? iWarning : an ? iPause : iAnalyze, false, running || ! an);
    analyze.setEnabled (running || ! isFile); hold.setEnabled (! isFile); setTool (hold, "HOLD", iHold, proc.on (ids::hold), false); setTool (copy, copied > 0 ? "LISTO" : "COPY", iCopy, copied > 0, false); setTool (gear, "", iGear, settingsOpen, false);
    for (int i = 0; i < 3; ++i)
    {
        const bool k = r.keyLevel != Level::unknown, t = r.tempoLevel != Level::unknown && i < r.numTempos; const int key = r.keys[(size_t) i].key; const double b = r.tempos[(size_t) i].bpm;
        auto chip = [&] (Tool& c, bool valid, const String& name, float score, bool lit) { const String n = valid ? name : String ("--"), t2 = valid ? String (score, 2) : String(); c.setEnabled (valid); if (c.text2 != t2) { c.text2 = t2; c.repaint(); } setTool (c, n, -1, valid && lit, false); };
        chip (*keyChips[i], k, k ? keyName (key).replace ("major", "maj").replace ("minor", "min") : String(), r.keys[(size_t) i].score, key == s.key); chip (*tempoChips[i], t, String (b, 1), r.tempos[(size_t) i].score, ! s.tap && std::abs (b - s.bpm) < 0.05);
    }

    // Repintar solo lo que cambio
    auto touch = [] (String& old, const String& next, std::initializer_list<Component*> cs) { if (old != next) { old = next; for (auto* c : cs) c->repaint(); } };
    touch (keyShown, String (s.key) + (s.keyManual ? "m" : "") + (s.keySaved ? "s" : "") + (r.stale ? "a" : "") + String ((int) r.keyLevel) + String (r.keys[0].score, 2), { &keyCard, &camelotCard, &relativeCard });
    touch (tempoShown, String (s.bpm, 1) + (s.tempoManual ? "m" : "") + (s.tap ? "t" : "") + (s.tempoSaved ? "s" : "") + (r.stale ? "a" : "") + String ((int) r.tempoLevel) + String (r.tempos[0].score, 2), { &tempoCard, &grid });
    Colour c = ink; touch (statusShown, statusText (c) + String (proc.hostBpm.load(), 1) + String (proc.hostNum.load()) + String (proc.fileProgress(), 2), { &status });
    String foot = String (r.chord) + "|" + String (r.meter) + "|" + db (peakDb) + db (rmsDb) + (clipHold > 0 ? "c" : ""); for (int i = 0; i < r.numChords; ++i) foot << "," << r.chords[(size_t) i].chord; touch (footShown, foot, { &footer });
    String ch = String (roundToInt (r.tuningKnown ? r.tuningCents : 999.0f)); for (float v : r.chroma) ch << "," << roundToInt (v * 100); touch (chromaShown, ch, { &chroma });
    const double view = r.viewStart * 1000 + r.viewFrames; if (! exactlyEqual (view, lastView)) { lastView = view; viewAge = 0; grid.repaint(); } else viewAge += dt;

    if (fs != lastFile) { if (fs == FileState::done && isFile) mascot.trigger (Mood::fileDone); lastFile = fs; }
    faceClock += dt;
    if (faceClock >= 0.083)      // 12 cuadros por segundo como mucho
    {
        MascotLogic::Input in; in.still = proc.on (ids::performance); in.clip = clipHold > 1.3; in.failed = isFile && fs == FileState::failed; in.running = running; in.file = isFile; in.frozen = ! isFile && (! proc.on (ids::analyze) || proc.on (ids::hold));
        in.signal = r.active; in.quiet = rmsDb < -45; in.unsure = r.keyLevel == Level::low; in.halfDouble = r.halfDouble; in.key = r.stale ? -1 : r.key(); in.bpm = r.stale ? 0 : r.bpm();
        if (in.bpm > 0 && r.tempoLevel >= Level::medium && viewAge < 0.3) in.beat = jmax (0.0, (r.viewStart + r.viewFrames * r.frameSeconds + viewAge - r.beatPhase) * in.bpm / 60.0 + 64.0);
        mascot.update (faceClock, in); faceClock = 0; const std::pair f { (int) mascot.mood() + (proc.on (ids::mascot) ? 0 : 100) + (in.still ? 1000 : 0), mascot.frame() }; if (f != faceShown) { faceShown = f; screen.repaint(); }
    }
}
void QmeeCanvas::clickKey (int i) { if (r.keyLevel != Level::unknown) { proc.selectKey (i == 0 ? -1 : r.keys[(size_t) i].key); refresh (0); } }
void QmeeCanvas::clickTempo (int i) { if (i < r.numTempos) { proc.selectTempo (i == 0 ? 0.0 : r.tempos[(size_t) i].bpm); refresh (0); } }
void QmeeCanvas::filesDropped (const StringArray& f, int, int) { if (! f.isEmpty()) { proc.analyzeFile (File (f[0])); refresh (0); } }
void QmeeCanvas::chooseFile()
{
    chooser = std::make_unique<FileChooser> ("Elegi un audio para analizar", File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.wma");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [safe = SafePointer<QmeeCanvas> (this)] (const FileChooser& f) { if (safe != nullptr && f.getResult() != File()) { safe->proc.analyzeFile (f.getResult()); safe->refresh (0); } });
}
void QmeeCanvas::exportFile (bool isJson)
{
    const String ext = isJson ? ".json" : ".csv"; chooser = std::make_unique<FileChooser> ("Guardar resultados", File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("analisis" + ext), "*" + ext);
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting, [safe = SafePointer<QmeeCanvas> (this), isJson] (const FileChooser& f)
    { if (safe != nullptr && f.getResult() != File() && ! f.getResult().replaceWithText (safe->proc.exportText (isJson))) AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "QMEE", "No pude guardar ahi"); });
}

//============================================================================== editor
QmeeEditor::QmeeEditor (QmeeProcessor& p) : AudioProcessorEditor (p), canvas (p)
{
    addAndMakeVisible (canvas); setResizable (true, true); setResizeLimits (760, 480, 2400, 1360); setSize (1200, 680);
}
void QmeeEditor::resized()       // ventana chica: se va la tele, los datos quedan legibles
{
    canvas.setCompact (getWidth() < 960); const float k = jmin ((float) getWidth() / (float) canvas.getWidth(), (float) getHeight() / (float) canvas.getHeight());
    canvas.setTransform (AffineTransform::scale (k).translated (((float) getWidth() - (float) canvas.getWidth() * k) * 0.5f, ((float) getHeight() - (float) canvas.getHeight() * k) * 0.5f));
}
