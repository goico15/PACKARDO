#include "PluginEditor.h"
#include "BinaryData.h"
#include <bit>

using namespace juce;
using S = asem::SendState;

namespace
{
const Colour navy { 0xff0e1526 }, deep { 0xff080e1a }, panelCol { 0xff141f36 }, strip { 0xff1a3047 }, cyan { 0xff35e9f5 }, violet { 0xffa66bfa },
    violetDark { 0xff2a1a4e }, textCol { 0xfff5f8ff }, soft { 0xffb9c7e2 }, muted { 0xff7f92b5 }, red { 0xffff4355 }, green { 0xff55de91 }, mint { 0xff3df0a8 },
    yellow { 0xffffd454 }, line { 0xff33466e }, frameBlue { 0xff6f8fd8 };

// Zonas del diseno, en unidades logicas.
const Rectangle<int> inputR { 24, 152, 216, 232 }, sendR { 960, 152, 216, 232 }, waveR { 256, 152, 688, 132 }, routeR { 256, 290, 688, 94 },
    camR { 852, 400, 328, 248 }, statusR { 856, 90, 320, 44 }, footR { 14, 612, 826, 52 };

// Rectangulo con esquinas en escalera de n pasos de u unidades: la forma base de todo el diseno.
Path stepped(Rectangle<float> r, int n, float u)
{
    const float L = r.getX(), T = r.getY(), R = r.getRight(), B = r.getBottom(), c = float(n) * u;
    Path p;
    p.startNewSubPath(L + c, T);
    p.lineTo(R - c, T);
    for (int i = 0; i < n; ++i) { p.lineTo(R - float(n - i) * u, T + float(i + 1) * u); p.lineTo(R - float(n - i - 1) * u, T + float(i + 1) * u); }
    p.lineTo(R, B - c);
    for (int i = 0; i < n; ++i) { p.lineTo(R - float(i + 1) * u, B - float(n - i) * u); p.lineTo(R - float(i + 1) * u, B - float(n - i - 1) * u); }
    p.lineTo(L + c, B);
    for (int i = 0; i < n; ++i) { p.lineTo(L + float(n - i) * u, B - float(i + 1) * u); p.lineTo(L + float(n - i - 1) * u, B - float(i + 1) * u); }
    p.lineTo(L, T + c);
    for (int i = 0; i < n; ++i) { p.lineTo(L + float(i + 1) * u, T + float(n - i) * u); p.lineTo(L + float(i + 1) * u, T + float(n - i - 1) * u); }
    p.closeSubPath();
    return p;
}

void frame(Graphics& g, Rectangle<int> r, Colour fill, Colour edge, int t = 3, int n = 2, float u = 3, bool glow = false)
{
    const auto f = r.toFloat();
    if (glow)
        for (int i = 3; i > 0; --i) { g.setColour(edge.withAlpha(0.07f)); g.fillPath(stepped(f.expanded(float(i) * 2), n, u)); }
    g.setColour(edge); g.fillPath(stepped(f, n, u));
    g.setColour(fill); g.fillPath(stepped(f.reduced(float(t)), n, u));
}

void bitmap(Graphics& g, const char* const* rows, int count, int x, int y, int u, Colour c)
{
    Path p;
    for (int j = 0; j < count; ++j)
        for (int i = 0; rows[j][i] != 0; ++i)
            if (rows[j][i] == 'X') p.addRectangle(float(x + i * u), float(y + j * u), float(u), float(u));
    g.setColour(c); g.fillPath(p);
}

// Iconos propios: sin logos de terceros.
const char* const noteIcon[] = { "...XXXXXXX", "...XXXXXXX", "...XX...XX", "...XX...XX", "...XX...XX", "...XX...XX", ".XXXX.XXXX", "XXXXXXXXXX", "XXXX.XXXX.", ".XX...XX.." };
const char* const airIcon[] = { "..X......X..", ".X........X.", "X..X....X..X", "X.X..XX..X.X", "X.X.XXXX.X.X", "X.X..XX..X.X", "X..X.XX.X..X", ".X...XX...X.", "..X..XX..X..", "....XXXX....", "....XXXX...." };

String stateText(S s)
{
    switch (s)
    {
        case S::Idle: return "STANDBY";
        case S::Connecting: return "CONNECTING";
        case S::Connected: return "CONNECTED";
        case S::Sending: return "SENDING AUDIO";
        case S::NoSignal: return "NO SIGNAL";
        case S::Reconnecting: return "RECONNECTING";
        case S::ReceiverMissing: return "RECEIVER MISSING";
        case S::Error: return "ERROR";
        case S::Disconnected: return "DISCONNECTED";
    }
    return {};
}
Colour stateColour(S s)
{
    switch (s)
    {
        case S::Sending: return red; // "al aire", como en el diseno aprobado
        case S::Connected: return cyan;
        case S::Idle: case S::Disconnected: return frameBlue;
        default: return yellow;
    }
}
String errorText(asem::SendError e)
{
    using E = asem::SendError;
    switch (e)
    {
        case E::Missing: return String::fromUTF8("ESE RECEPTOR YA NO ESTÁ ABIERTO");
        case E::Busy: return "EL RECEPTOR YA TIENE OTRO PLUGIN CONECTADO";
        case E::Denied: return "ACCESO DENEGADO: MISMOS PERMISOS EN OBS Y FL";
        case E::Handshake: return String::fromUTF8("EL RECEPTOR NO RESPONDIÓ");
        case E::Lost: return String::fromUTF8("SE CORTÓ LA CONEXIÓN CON OBS");
        case E::Rejected: return String::fromUTF8("EL RECEPTOR RECHAZÓ LOS DATOS");
        case E::Io: return String::fromUTF8("ERROR DE COMUNICACIÓN LOCAL");
        default: return {};
    }
}

constexpr int ticksDb[] { 0, -6, -12, -18, -24, -36, -48, -60 };
// Escala de los medidores: marcas equidistantes, como en el diseno. 0 = arriba (0 dBFS), 1 = abajo.
float meterPos(float db)
{
    for (int i = 0; i < 7; ++i)
        if (db >= float(ticksDb[i + 1])) return jmax(0.0f, (float(i) + (float(ticksDb[i]) - db) / float(ticksDb[i] - ticksDb[i + 1])) / 7.0f);
    return 1.0f;
}
} // namespace

//==============================================================================
StreamLook::StreamLook() : pixel(Typeface::createSystemTypefaceFor(BinaryData::AsemPixel_ttf, BinaryData::AsemPixel_ttfSize))
{
    setColour(PopupMenu::backgroundColourId, deep);
    setColour(PopupMenu::textColourId, textCol);
    setColour(PopupMenu::highlightedBackgroundColourId, violet);
    setColour(PopupMenu::highlightedTextColourId, deep);
    setColour(ComboBox::textColourId, textCol);
    setColour(Slider::textBoxTextColourId, textCol);
    setColour(Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour(Slider::textBoxBackgroundColourId, Colours::transparentBlack);
    setColour(Slider::textBoxHighlightColourId, violet);
    setColour(TextEditor::backgroundColourId, deep);
    setColour(TextEditor::textColourId, textCol);
    setColour(TextEditor::focusedOutlineColourId, Colours::transparentBlack);
    setColour(CaretComponent::caretColourId, cyan);
}

void StreamLook::drawLabel(Graphics& g, Label& l)
{
    const bool value = dynamic_cast<Slider*>(l.getParentComponent()) != nullptr;
    const float alpha = l.isEnabled() ? 1.0f : 0.45f;
    if (value) frame(g, l.getLocalBounds(), deep, cyan.interpolatedWith(line, l.isEnabled() ? 0.0f : 0.8f), 3, 2, 3);
    if (l.isBeingEdited()) return;
    g.setColour((value ? textCol : l.findColour(Label::textColourId)).withMultipliedAlpha(alpha));
    g.setFont(font(2));
    g.drawText(l.getText(), l.getLocalBounds().reduced(value ? 0 : 4, 0), value ? Justification::centred : Justification::centredLeft, false);
}

// Interruptor principal: verde invita a conectar; conectado muestra la accion de cortar.
void StreamLook::drawButtonBackground(Graphics& g, Button& b, const Colour&, bool over, bool down)
{
    const bool active = b.getToggleState(), on = b.isEnabled();
    const auto r = b.getLocalBounds().reduced(4);
    const auto edge = !on ? line : active ? red : mint;
    const auto fill = !on ? panelCol : active ? (over ? Colour(0xff4a1626) : Colour(0xff34111f)) : over ? mint.brighter(0.25f) : Colour(0xff2fd694);
    frame(g, r, down ? fill.darker(0.25f) : fill, b.hasKeyboardFocus(true) ? textCol : edge, 4, 4, 3, on);
    if (on && !active) { g.setColour(Colours::white.withAlpha(0.28f)); g.fillRect(r.getX() + 16, r.getY() + 6, r.getWidth() - 32, 4); }
    const int size = r.getHeight() - 2;
    const Rectangle<int> knob(active ? r.getRight() - size - 1 : r.getX() + 1, r.getY() + 1, size, size);
    frame(g, knob, on ? textCol : muted, on ? (active ? red : cyan) : line, 4, 4, 3);
}
void StreamLook::drawButtonText(Graphics& g, TextButton& b, bool, bool)
{
    const bool active = b.getToggleState();
    auto r = b.getLocalBounds();
    if (active) r.removeFromRight(56); else r.removeFromLeft(56);
    g.setFont(font(3));
    g.setColour(!b.isEnabled() ? muted : active ? Colour(0xffffb3bb) : Colour(0xff06281c));
    g.drawText(b.getButtonText(), r, Justification::centred, false);
}
void StreamLook::drawToggleButton(Graphics& g, ToggleButton& b, bool over, bool)
{
    const bool on = b.getToggleState();
    const auto c = b.getButtonText() == "MUTE" ? red : mint;
    const auto r = b.getLocalBounds().reduced(2);
    frame(g, r, on ? c.withMultipliedBrightness(0.45f) : over ? strip : panelCol, b.hasKeyboardFocus(true) ? textCol : on ? c : frameBlue.withMultipliedBrightness(0.7f), 3, 4, 3, on);
    const int size = r.getHeight() - 8;
    frame(g, { on ? r.getRight() - size - 4 : r.getX() + 4, r.getY() + 4, size, size }, on ? textCol : soft, on ? c.brighter(0.4f) : muted, 3, 3, 3);
    g.setFont(font(2)); g.setColour(on ? textCol : soft);
    g.drawText(on ? "ON" : "OFF", on ? r.withTrimmedRight(size) : r.withTrimmedLeft(size), Justification::centred, false);
}
void StreamLook::drawLinearSlider(Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider& s)
{
    const int cy = y + h / 2, p = roundToInt(pos);
    const float a = s.isEnabled() ? 1.0f : 0.45f;
    const Rectangle<int> track(x - 8, cy - 7, w + 16, 14);
    frame(g, track, deep, line, 2, 2, 2);
    g.setColour(violet.withMultipliedAlpha(a)); g.fillRect(track.getX() + 4, cy - 4, jmax(0, p - track.getX() - 4), 8);
    g.setColour(Colours::white.withAlpha(0.3f * a)); g.fillRect(track.getX() + 4, cy - 4, jmax(0, p - track.getX() - 4), 2);
    frame(g, { p - 10, cy - 18, 20, 36 }, s.isEnabled() ? (s.isMouseOverOrDragging() ? textCol : cyan) : muted, s.hasKeyboardFocus(true) ? textCol : deep, 3, 2, 2);
    g.setColour(deep.withAlpha(0.6f)); g.fillRect(p - 1, cy - 9, 2, 18);
}
void StreamLook::drawComboBox(Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& c)
{
    const auto edge = c.hasKeyboardFocus(true) ? textCol : c.isEnabled() ? cyan : line;
    frame(g, { 0, 0, w, h }, deep, edge, 3, 2, 3);
    Path p;
    for (int i = 0; i < 4; ++i) p.addRectangle(float(w - 34 + i * 3), float(h / 2 - 6 + i * 3), float(21 - i * 6), 3.0f);
    g.setColour(c.isEnabled() ? textCol : muted); g.fillPath(p);
}
void StreamLook::positionComboBoxText(ComboBox& c, Label& l) { l.setBounds(10, 3, c.getWidth() - 50, c.getHeight() - 6); }
void StreamLook::drawPopupMenuBackground(Graphics& g, int w, int h) { g.fillAll(deep); g.setColour(cyan); g.drawRect(0, 0, w, h, 2); }

static AttributedString tipText(const StreamLook& l, const String& t)
{
    AttributedString a; a.setJustification(Justification::centredLeft); a.append(t, l.font(1).withHeight(18.0f), textCol);
    return a;
}
Rectangle<int> StreamLook::getTooltipBounds(const String& t, Point<int> pos, Rectangle<int> area)
{
    TextLayout tl; tl.createLayout(tipText(*this, t), 380.0f);
    const int w = int(tl.getWidth()) + 24, h = int(tl.getHeight()) + 18;
    return Rectangle<int>(pos.x > area.getCentreX() ? pos.x - w - 12 : pos.x + 16, pos.y > area.getCentreY() ? pos.y - h - 8 : pos.y + 18, w, h).constrainedWithin(area);
}
void StreamLook::drawTooltip(Graphics& g, const String& t, int w, int h)
{
    g.fillAll(violetDark); g.setColour(violet); g.drawRect(0, 0, w, h, 2);
    TextLayout tl; tl.createLayout(tipText(*this, t), 380.0f); tl.draw(g, Rectangle<int>(w, h).reduced(12, 8).toFloat());
}

//==============================================================================
bool SenderPanel::Meter::feed(float peak)
{
    const auto was = *this;
    const float db = Decibels::gainToDecibels(peak, -90.0f);
    level = jmax(db, level - 1.2f);
    if (db >= hold) { hold = db; holdTicks = 45; }
    else if (--holdTicks < 0) hold = jmax(-90.0f, hold - 0.8f);
    if (peak >= 1.0f) clipTicks = 60; else if (clipTicks > 0) --clipTicks;
    level = jmax(level, -90.0f);
    return level != was.level || hold != was.hold || (clipTicks > 0) != (was.clipTicks > 0);
}

SenderPanel::SenderPanel(SenderProcessor& p)
    : proc(p), gainAt(p.params, "sendGainDb", gain), bufferAt(p.params, "targetBufferMs", buffer),
      muteAt(p.params, "sendMute", mute), reconnectAt(p.params, "reconnect", reconnect)
{
    setLookAndFeel(&look);
    setOpaque(true);
    setSize(1200, 680);
    atlas = ImageCache::getFromMemory(BinaryData::animation_atlas_png, BinaryData::animation_atlas_pngSize);
    const auto json = JSON::parse(String::fromUTF8(BinaryData::animation_states_json, BinaryData::animation_states_jsonSize));
    if (auto* states = json["states"].getDynamicObject())
        for (auto& s : states->getProperties())
            if (auto* frames = s.value["frames"].getArray())
                for (auto& f : *frames)
                {
                    const auto r = f["rect"];
                    const Rectangle<int> rect(r[0], r[1], r[2], r[3]);
                    if (atlas.getBounds().contains(rect)) sprites[s.name.toString()].push_back({ rect, jmax(40, int(f["duration_ms"])) });
                }

    for (auto* c : std::initializer_list<Component*> { &connect, &destination, &gain, &buffer, &mute, &reconnect })
    {
        addAndMakeVisible(c);
        c->setWantsKeyboardFocus(true);
    }
    for (auto* s : { &gain, &buffer })
    {
        s->setLookAndFeel(&look);
        s->setSliderStyle(Slider::LinearHorizontal);
        s->setTextBoxStyle(Slider::TextBoxRight, false, 118, 40);
    }
    gain.setTextValueSuffix(" dB"); gain.setDoubleClickReturnValue(true, 0.0);
    buffer.setTextValueSuffix(" ms"); buffer.setDoubleClickReturnValue(true, 25.0);
    connect.setBounds(20, 406, 330, 60);
    destination.setBounds(546, 412, 288, 48);
    gain.setBounds(168, 488, 406, 48);
    mute.setBounds(740, 490, 96, 44);
    buffer.setBounds(168, 550, 406, 48);
    reconnect.setBounds(740, 552, 96, 44);

    connect.setTitle("Conectar o desconectar"); destination.setTitle("Receptor de destino");
    gain.setTitle("Ganancia de envio"); buffer.setTitle("Buffer de transporte");
    gain.setTooltip(String::fromUTF8("Volumen de la copia que va a OBS. No cambia lo que suena en FL Studio."));
    mute.setTooltip("Silencia solo lo que recibe OBS.");
    buffer.setTooltip(String::fromUTF8("Más bajo: menos demora. Más alto: más resistente a cortes. Se aplica al conectar."));
    reconnect.setTooltip(String::fromUTF8("Si se corta, vuelve a conectar solo. Nunca conecta al abrir un proyecto."));
    destination.setTooltip(String::fromUTF8("El código aparece en las propiedades de la fuente en OBS."));
    destination.setTextWhenNothingSelected("ELEGIR RECEPTOR");
    destination.setTextWhenNoChoicesAvailable("NO HAY RECEPTORES");

    connect.onClick = [this]
    {
        snap = proc.client.snapshot();
        if (isActive()) proc.client.disconnect();
        else if (const int i = destination.getSelectedItemIndex(); i >= 0) proc.connectTo(codes[i]);
        timerCallback();
    };
    reconnect.onClick = [this] { proc.client.setAutoReconnect(reconnect.getToggleState()); };

    refreshReceivers();
    timerCallback();
    startTimerHz(30);
}

SenderPanel::~SenderPanel()
{
    for (auto* s : { &gain, &buffer }) s->setLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

bool SenderPanel::isActive() const
{
    return snap.state == S::Connecting || snap.state == S::Connected || snap.state == S::Sending || snap.state == S::NoSignal || snap.state == S::Reconnecting;
}

void SenderPanel::refreshReceivers()
{
    StringArray found;
    for (auto& c : asem::listReceivers()) found.add(c);
    if (found == codes) return;
    const int selected = destination.getSelectedItemIndex();
    const auto current = selected >= 0 ? codes[selected] : proc.destination;
    codes = found;
    destination.clear(dontSendNotification);
    for (int i = 0; i < codes.size(); ++i) destination.addItem("OBS " + codes[i].substring(0, 4) + "-" + codes[i].substring(4), i + 1);
    // Con un unico receptor se preselecciona; conectar sigue siendo un clic explicito.
    destination.setSelectedItemIndex(codes.contains(current) ? codes.indexOf(current) : codes.size() == 1 ? 0 : -1, dontSendNotification);
}

void SenderPanel::timerCallback()
{
    const auto before = snap.state;
    snap = proc.client.snapshot();
    const bool active = isActive();
    ++ticks;
    if (ticks % 30 == 0 && !active) refreshReceivers();
    connect.setToggleState(active, dontSendNotification);
    connect.setButtonText(active ? "DISCONNECT" : "CONNECT");
    connect.setEnabled(active || destination.getSelectedItemIndex() >= 0);
    destination.setEnabled(!active);
    buffer.setEnabled(!active);
    // En silencio no hay nada que redibujar.
    bool inMoved = false, outMoved = false;
    for (int c = 0; c < 2; ++c) { inMoved |= in[c].feed(proc.inputPeak[c].exchange(0)); outMoved |= out[c].feed(proc.sendPeak[c].exchange(0)); }
    const auto wave = proc.wavePos.load(std::memory_order_acquire);
    const bool waveMoved = wave != lastWave;
    lastWave = wave;

    const auto want = mascotState();
    if (want != sprite) { sprite = want; spriteFrame = 0; spriteMs = 0; repaint(camR); }
    else if (const auto it = sprites.find(sprite); it != sprites.end())
    {
        spriteMs += 1000.0 / 30;
        if (spriteMs >= it->second[spriteFrame].ms) { spriteMs = 0; spriteFrame = (spriteFrame + 1) % it->second.size(); repaint(camR); }
    }
    if (inMoved) repaint(inputR);
    if (outMoved) repaint(sendR);
    if (waveMoved || before != snap.state || ticks % 10 == 0) repaint(waveR);
    if (before != snap.state || ticks % 10 == 0) { repaint(statusR.expanded(8)); repaint(routeR); repaint(footR); }
}

String SenderPanel::mascotState() const
{
    switch (snap.state)
    {
        case S::Error: return "ERROR";
        case S::ReceiverMissing: return "RECEIVER_MISSING";
        case S::Connecting: return "CONNECTING";
        case S::Reconnecting: return "RECONNECTING";
        default: break;
    }
    if (out[0].clipTicks > 0 || out[1].clipTicks > 0) return "CLIPPING";
    if (snap.linked && mute.getToggleState()) return "MUTE";
    if (snap.state == S::Sending) return "SENDING";
    if (snap.state == S::NoSignal) return "NO_SIGNAL";
    if (snap.state == S::Connected) return "CONNECTED";
    return "IDLE";
}

// Una linea que dice que hacer ahora; vacia cuando todo anda.
String SenderPanel::hint() const
{
    if (snap.state == S::Error || snap.state == S::ReceiverMissing || snap.state == S::Reconnecting) return errorText(snap.error);
    if (snap.state == S::NoSignal) return mute.getToggleState() ? String::fromUTF8("EL ENVÍO ESTÁ EN MUTE") : String::fromUTF8("CONECTADO: DALE PLAY EN FL STUDIO");
    if (isActive()) return {};
    if (codes.isEmpty()) return String::fromUTF8("AGREGÁ LA FUENTE EN OBS PARA EMPEZAR");
    if (destination.getSelectedItemIndex() < 0) return String::fromUTF8("ELEGÍ UN RECEPTOR EN DESTINATION");
    return {};
}

String SenderPanel::getTooltip()
{
    const auto p = getMouseXYRelative();
    if (!footR.contains(p) || p.x < 312) return {};
    if (p.x < 452) return String::fromUTF8("Frecuencia de muestreo de FL Studio.");
    if (p.x < 580) return String::fromUTF8("Tamaño de bloque de FL Studio, en muestras.");
    if (p.x < 700) return String::fromUTF8("Demora medida hasta entregar el audio a OBS. OBS suma la suya.");
    return "Muestras perdidas: " + String(snap.localDrops + snap.remote.framesDropped) + ". Cortes de audio: " + String(snap.remote.underruns) + ".";
}

//==============================================================================
void SenderPanel::paintBackdrop(Graphics& g) const
{
    g.fillAll(Colour(0xff04070e));
    frame(g, { 6, 6, 1188, 668 }, navy, cyan, 4, 3, 4, true);
    { // trama sutil
        Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(12, 12, 1176, 656);
        Path dots;
        for (int y = 20; y < 668; y += 12) for (int x = 20 + (y / 12 % 2) * 6; x < 1184; x += 12) dots.addRectangle(float(x), float(y), 2.0f, 2.0f);
        g.setColour(Colour(0xff17223b)); g.fillPath(dots);
        g.setColour(Colour(0xff0a101e)); g.fillRect(12, 12, 1176, 60); g.fillRect(228, 72, 744, 12);
    }

    // Encabezado con escalon central.
    Path head;
    head.addRectangle(10.0f, 72.0f, 210.0f, 4.0f); head.addRectangle(980.0f, 72.0f, 210.0f, 4.0f); head.addRectangle(228.0f, 84.0f, 744.0f, 4.0f);
    for (int i = 0; i < 3; ++i) { head.addRectangle(216.0f + float(i) * 4, 72.0f + float(i) * 4, 4.0f, 8.0f); head.addRectangle(980.0f - float(i) * 4, 72.0f + float(i) * 4, 4.0f, 8.0f); }
    g.setColour(cyan); g.fillPath(head, AffineTransform());

    const String title = "AHI SE ESCUCHA MEJOR?";
    const auto tf = look.font(4);
    const int tw = GlyphArrangement::getStringWidthInt(tf, title), tx = 600 - tw / 2;
    g.setFont(tf);
    g.setColour(violet.withAlpha(0.55f)); g.drawText(title, tx + 4, 22, tw + 20, 48, Justification::centredLeft, false);
    g.setColour(textCol); g.drawText(title, tx, 18, tw + 20, 48, Justification::centredLeft, false);
    static constexpr int bars[] { 8, 16, 12, 24, 32, 44, 36, 24, 28, 16, 8 };
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < 11; ++i)
        {
            const int x = (side == 0 ? tx - 24 - 11 * 12 : tx + tw + 20) + i * 12;
            g.setColour(violet); g.fillRect(x, 62 - bars[i], 8, bars[i]);
            g.setColour(Colours::white.withAlpha(0.25f)); g.fillRect(x, 62 - bars[i], 8, 4);
        }
    g.setFont(look.font(2));
    frame(g, { 28, 24, 82, 34 }, panelCol, frameBlue, 3, 2, 3); g.setColour(soft); g.drawText("VST3", 28, 24, 82, 34, Justification::centred, false);
    frame(g, { 1090, 24, 82, 34 }, panelCol, frameBlue, 3, 2, 3); g.setColour(soft); g.drawText("X64", 1090, 24, 82, 34, Justification::centred, false);

    g.setFont(look.font(3)); g.setColour(soft); g.drawText("MODE:", 32, 92, 120, 40, Justification::centredLeft, false);
    frame(g, { 146, 90, 220, 44 }, violetDark, violet, 3, 3, 3, true);
    g.setColour(textCol); g.drawText("OBS SEND", 146, 90, 220, 44, Justification::centred, false);

    auto divider = [&](int x, int y, int w, int h) { g.setColour(line); g.fillRect(x, y, w, h); };
    divider(24, 392, 816, 2); divider(24, 476, 816, 2); divider(24, 606, 816, 2);
    divider(364, 406, 2, 60); divider(586, 488, 2, 108);

    g.setFont(look.font(2)); g.setColour(soft);
    g.drawText("DESTINATION:", 380, 412, 170, 48, Justification::centredLeft, false);
    g.drawText("SEND GAIN:", 28, 488, 140, 48, Justification::centredLeft, false);
    g.drawText("BUFFER:", 28, 550, 140, 48, Justification::centredLeft, false);
    g.drawText("MUTE:", 602, 490, 130, 44, Justification::centredLeft, false);
    g.drawText("RECONNECT:", 602, 552, 138, 44, Justification::centredLeft, false);

    frame(g, camR, deep, cyan, 4, 3, 4, true);
    frame(g, waveR, deep, frameBlue, 3, 3, 3);
    for (auto r : { inputR, sendR }) frame(g, r, deep, cyan, 3, 3, 3, true);
}

void SenderPanel::paintMeter(Graphics& g, Rectangle<int> r, const String& title, const Meter (&m)[2]) const
{
    g.setColour(strip); g.fillRect(r.getX() + 6, r.getY() + 6, r.getWidth() - 12, 28);
    g.setFont(look.font(2)); g.setColour(textCol);
    g.drawText(title, r.getX() + 16, r.getY() + 6, 100, 28, Justification::centredLeft, false);
    const bool clip = m[0].clipTicks > 0 || m[1].clipTicks > 0;
    const float hold = jmax(m[0].hold, m[1].hold);
    g.setColour(clip ? red : muted);
    g.drawText(clip ? "CLIP" : hold > -60 ? String(hold, 1) : "-", r.getX() + 100, r.getY() + 6, 102, 28, Justification::centredRight, false);

    const int top = r.getY() + 46, height = 154, cells = 26;
    for (int i = 0; i < 8; ++i)
    {
        const int y = top + i * height / 7;
        g.setColour(soft); g.drawText(String(ticksDb[i]), r.getX() + 8, y - 12, 50, 24, Justification::centredRight, false);
        g.setColour(line); g.fillRect(r.getX() + 64, y - 1, 10, 2);
    }
    for (int c = 0; c < 2; ++c)
    {
        const int x = r.getX() + 82 + c * 62, w = 48;
        frame(g, { x - 5, top - 7, w + 10, height + 14 }, Colour(0xff0b1322), m[c].clipTicks > 0 ? red : frameBlue.withMultipliedBrightness(0.7f), 3, 1, 3);
        const float level = 1.0f - meterPos(m[c].level), held = 1.0f - meterPos(m[c].hold);
        const int heldCell = m[c].hold > -60 ? jlimit(0, cells - 1, int(held * cells)) : -1;
        for (int i = 0; i < cells; ++i)
        {
            const float at = float(i) / cells;
            const bool on = m[c].level > -60 && level > at;
            const auto col = at > 0.93f ? red : at < 0.45f ? green.withMultipliedBrightness(0.8f + 0.45f * at) : green.interpolatedWith(yellow, jmin(1.0f, (at - 0.45f) / 0.3f));
            g.setColour(on || i == heldCell ? col : Colour(0xff121c31));
            g.fillRect(x, top + height - (i + 1) * height / cells + 1, w, 4);
        }
        g.setColour(violet); g.drawText(c == 0 ? "L" : "R", x, top + height + 6, w, 24, Justification::centred, false);
    }
}

void SenderPanel::paintWave(Graphics& g) const
{
    const auto a = waveR.reduced(8, 7);
    const int mid = a.getCentreY();
    g.setColour(Colour(0xff111b31));
    for (int x = a.getX() + 44; x < a.getRight(); x += 48) g.fillRect(x, a.getY(), 2, a.getHeight());
    for (int k : { -1, 1 }) g.fillRect(a.getX(), mid + k * a.getHeight() / 4, a.getWidth(), 2);
    g.setColour(cyan.withAlpha(0.45f)); g.fillRect(a.getX(), mid - 1, a.getWidth(), 2);

    const auto w = proc.wavePos.load(std::memory_order_acquire);
    const int columns = a.getWidth() / 4; // barras de 3 con 1 de separacion
    const float half = float(a.getHeight()) * 0.5f;
    Path outer, inner;
    for (int i = 0; i < columns; ++i)
    {
        if (uint32_t(i) >= w || i >= SenderProcessor::kWave - 1) break;
        const auto v = proc.wave[(w - 1 - uint32_t(i)) % SenderProcessor::kWave].load(std::memory_order_relaxed);
        const float lo = jlimit(-1.0f, 1.0f, std::bit_cast<float>(uint32_t(v >> 32))), hi = jlimit(-1.0f, 1.0f, std::bit_cast<float>(uint32_t(v)));
        const float up = std::round(hi * half / 2) * 2, down = std::round(-lo * half / 2) * 2, x = float(a.getRight() - 3 - i * 4);
        if (up + down < 2) continue;
        outer.addRectangle(x, float(mid) - up, 3.0f, up + down);
        inner.addRectangle(x, float(mid) - up * 0.5f, 3.0f, (up + down) * 0.5f);
    }
    const bool live = snap.state == S::Sending;
    g.setColour(live ? cyan : frameBlue); g.fillPath(outer);
    g.setColour(Colours::white.withAlpha(0.45f)); g.fillPath(inner);

    if (const auto t = hint(); t.isNotEmpty())
    {
        const bool bad = snap.state == S::Error || snap.state == S::ReceiverMissing || snap.state == S::Reconnecting;
        const int tw = GlyphArrangement::getStringWidthInt(look.font(2), t) + 40;
        const auto r = Rectangle<int>(tw, 40).withCentre({ a.getCentreX(), mid });
        frame(g, r, bad ? Colour(0xff33290d) : violetDark, bad ? yellow : violet, 3, 2, 3);
        g.setFont(look.font(2)); g.setColour(textCol); g.drawText(t, r, Justification::centred, false);
    }
}

void SenderPanel::paintRoute(Graphics& g) const
{
    const bool live = snap.state == S::Sending;
    const auto boxCol = Colour(0xff1b1838);
    frame(g, { 312, 304, 250, 66 }, boxCol, violet, 3, 3, 3);
    frame(g, { 638, 304, 250, 66 }, snap.linked ? Colour(0xff10302a) : boxCol, snap.linked ? mint : violet, 3, 3, 3, live);
    bitmap(g, noteIcon, 10, 332, 322, 3, yellow);
    bitmap(g, airIcon, 11, 662, 320, 3, snap.linked ? mint : soft);
    g.setFont(look.font(3)); g.setColour(textCol);
    g.drawText("FL STUDIO", 372, 304, 184, 66, Justification::centred, false);
    g.drawText("OBS", 704, 304, 172, 66, Justification::centred, false);
    Path arrow;
    const int shift = live ? (ticks / 5 % 3) * 4 : 0; // avanza solo mientras hay audio confirmado
    arrow.addRectangle(574.0f, 333.0f, 40.0f, 8.0f);
    for (int i = 0; i < 5; ++i) arrow.addRectangle(606.0f + float(i) * 4, 321.0f + float(i) * 4 - 0.0f, 4.0f, 32.0f - float(i) * 8 > 0 ? 32.0f - float(i) * 8 : 4.0f);
    g.setColour(live ? cyan : line.brighter(0.4f)); g.fillPath(arrow);
    if (live) { g.setColour(Colours::white.withAlpha(0.8f)); g.fillRect(578 + shift * 3, 335, 8, 4); }
}

void SenderPanel::paintFooter(Graphics& g) const
{
    // Pestana de estado con borde en escalera.
    Path tab;
    tab.addRectangle(10.0f, 616.0f, 272.0f, 48.0f);
    for (int i = 0; i < 6; ++i) tab.addRectangle(282.0f + float(i) * 4, 616.0f + float(i) * 8, 4.0f, 48.0f - float(i) * 8);
    g.setColour(violetDark); g.fillPath(tab);
    Path top;
    top.addRectangle(10.0f, 614.0f, 274.0f, 4.0f);
    for (int i = 0; i < 6; ++i) top.addRectangle(282.0f + float(i) * 4, 616.0f + float(i) * 8, 4.0f, 10.0f);
    g.setColour(violet); g.fillPath(top); g.fillRect(306, 660, 534, 4);

    const bool problem = snap.state == S::Error || snap.state == S::ReceiverMissing;
    const auto dot = snap.linked ? mint : problem ? yellow : connect.isEnabled() ? cyan : muted;
    frame(g, { 26, 631, 16, 16 }, dot, dot.withAlpha(0.4f), 3, 1, 3);
    g.setFont(look.font(2)); g.setColour(snap.linked ? mint : soft);
    g.drawText(snap.linked ? "CONECTADO A OBS" : isActive() ? "CONECTANDO..." : problem ? "REVISAR" : connect.isEnabled() ? "LISTO P/CONECTAR" : "SIN RECEPTOR",
               52, 616, 236, 46, Justification::centredLeft, false);

    const auto rate = proc.hostRate.load();
    const bool measured = snap.linked && snap.remote.delayUs > 0;
    const uint64_t lost = snap.localDrops + snap.remote.framesDropped, cuts = snap.remote.underruns;
    struct { String t; int x, w; Colour c; } chips[] = {
        { rate > 0 ? String(rate / 1000.0, 1) + " KHZ" : String("- KHZ"), 318, 128, soft },
        { rate > 0 ? "BLK " + String(proc.hostBlock.load()) : String("BLK -"), 454, 120, soft },
        { measured ? String(snap.remote.delayUs / 1000.0, 1) + " MS" : String("- MS"), 582, 112, measured ? cyan : soft },
        { (lost > 0 ? "DROPS " : "CORTES ") + String(lost > 0 ? jmin<uint64_t>(lost, 99999) : cuts), 702, 134, lost + cuts > 0 ? yellow : soft } };
    for (auto& c : chips)
    {
        frame(g, { c.x, 620, c.w, 34 }, panelCol, c.c == soft ? line.brighter(0.3f) : c.c.withMultipliedBrightness(0.75f), 2, 2, 2);
        g.setColour(c.c); g.drawText(c.t, c.x, 620, c.w, 34, Justification::centred, false);
    }
}

void SenderPanel::paint(Graphics& g)
{
    const float scale = jlimit(0.5f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (backdrop.isNull() || std::abs(scale - backdropScale) > 0.001f)
    {
        backdropScale = scale;
        backdrop = Image(Image::RGB, roundToInt(1200 * scale), roundToInt(680 * scale), false);
        Graphics b(backdrop);
        b.addTransform(AffineTransform::scale(scale));
        paintBackdrop(b);
    }
    g.setImageResamplingQuality(Graphics::lowResamplingQuality); // ya esta a la escala exacta de pantalla
    g.drawImageTransformed(backdrop, AffineTransform::scale(1200.0f / float(backdrop.getWidth()), 680.0f / float(backdrop.getHeight())));

    auto dirty = [&](Rectangle<int> r) { return g.clipRegionIntersects(r); };
    if (dirty(statusR.expanded(8)))
    {
        const auto col = stateColour(snap.state);
        frame(g, statusR, navy.interpolatedWith(col, 0.2f), col, 4, 3, 3, true);
        const auto t = stateText(snap.state);
        const auto f = look.font(t.length() > 14 ? 2 : 3);
        const int tw = GlyphArrangement::getStringWidthInt(f, t), x = statusR.getCentreX() - (tw + 28) / 2;
        const bool lit = snap.state != S::Sending || ticks / 15 % 2 == 0;
        frame(g, { x, 104, 16, 16 }, col.withMultipliedBrightness(lit ? 1.0f : 0.65f), col.withMultipliedBrightness(0.6f), 3, 1, 3);
        g.setFont(f); g.setColour(col.interpolatedWith(textCol, 0.25f));
        g.drawText(t, x + 28, 90, tw + 10, 44, Justification::centredLeft, false);
    }
    if (dirty(inputR)) paintMeter(g, inputR, "INPUT", in);
    if (dirty(sendR)) paintMeter(g, sendR, "SEND", out);
    if (dirty(waveR)) paintWave(g);
    if (dirty(routeR)) paintRoute(g);
    if (dirty(footR)) paintFooter(g);
    if (dirty(camR))
        if (const auto it = sprites.find(sprite); it != sprites.end())
        {
            const auto r = it->second[jmin(spriteFrame, it->second.size() - 1)].rect;
            const auto to = camR.reduced(4);
            Graphics::ScopedSaveState save(g);
            g.reduceClipRegion(stepped(to.toFloat(), 3, 4));
            g.setImageResamplingQuality(Graphics::lowResamplingQuality);
            g.drawImage(atlas, to.getX(), to.getY(), to.getWidth(), to.getHeight(), r.getX(), r.getY(), r.getWidth(), r.getHeight());
        }
}

//==============================================================================
SenderEditor::SenderEditor(SenderProcessor& p) : AudioProcessorEditor(p), panel(p)
{
    addAndMakeVisible(panel);
    setResizable(true, true);
    setResizeLimits(760, 431, 2400, 1360);
    getConstrainer()->setFixedAspectRatio(1200.0 / 680.0);
    // A 1200x680 cada pixel del diseno cae justo en la pantalla; en pantallas chicas, tres cuartos.
    const auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay();
    const bool roomy = d == nullptr || (d->userArea.getWidth() >= 1300 && d->userArea.getHeight() >= 800);
    setSize(roomy ? 1200 : 900, roomy ? 680 : 510);
}
void SenderEditor::paint(Graphics& g) { g.fillAll(Colours::black); }
void SenderEditor::resized()
{
    const float s = jmin(float(getWidth()) / 1200.0f, float(getHeight()) / 680.0f);
    panel.setTransform(AffineTransform::scale(s).translated((float(getWidth()) - 1200 * s) / 2, (float(getHeight()) - 680 * s) / 2));
}
