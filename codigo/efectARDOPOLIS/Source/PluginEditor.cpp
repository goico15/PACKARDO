#include "PluginEditor.h"
#include "BinaryData.h"
#include "Version.h"
using namespace juce;

namespace
{
    const Colour bg { 0xff101014 }, panel { 0xff292929 }, deep { 0xff09090d }, border { 0xff53535f },
                 ink { 0xfff5f5f5 }, dim { 0xff9b9ba8 }, toxic { 0xff39ff14 }, red { 0xffff004d };

    Image asset (const String& file)
    {
        if (file.isEmpty()) return {};
        for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
            if (file == BinaryData::originalFilenames[i])
            {
                int size = 0;
                const auto* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
                return ImageCache::getFromMemory (data, size);
            }
        jassertfalse;
        return {};
    }

    Font mono (float height) { return Font (FontOptions ("Consolas", height, Font::plain)); }

    void box (Graphics& g, Rectangle<int> r, Colour fill, Colour line = border)
    {
        g.setColour (fill);  g.fillRect (r);
        g.setColour (line);  g.drawRect (r, 2);
    }

    void text (Graphics& g, const String& s, int x, int y, int w, Colour c, float size = 19.0f,
               Justification j = Justification::centredLeft)
    {
        g.setColour (c); g.setFont (mono (size));
        g.drawText (s, x, y, w, 24, j, false);
    }

    String clock (double seconds, bool millis = true)
    {
        const int ms = jmax (0, roundToInt (seconds * 1000.0));
        return millis ? String::formatted ("%02d:%02d.%03d", ms / 60000, (ms / 1000) % 60, ms % 1000)
                      : String::formatted ("%02d:%02d", ms / 60000, (ms / 1000) % 60);
    }

    String valueText (Unit u, float v)
    {
        switch (u)
        {
            case Unit::percent:   return String (roundToInt (v)) + "%";
            case Unit::division:  return divisionName (roundToInt (v));
            case Unit::ms:        return String (roundToInt (v)) + "MS";
            case Unit::hz:        return v >= 1000 ? String (v / 1000.0f, 1) + "KHZ" : String (roundToInt (v)) + "HZ";
            case Unit::db:        return String (v, 1) + "DB";
            case Unit::bits:      return String (roundToInt (v)) + "BIT";
            case Unit::mode:      return StringArray { "LOWPASS", "HIPASS", "BAND" }[roundToInt (v)];
            case Unit::semitones: return (v > 0 ? "+" : "") + String (roundToInt (v)) + "ST";
            case Unit::plain:     return String (v, 2);
            case Unit::slowHz:    return String (v, 2) + "HZ";
            case Unit::integer:   return String (roundToInt (v));
            default:              return {};
        }
    }

    const ParamDef fadeDef { "FADE", Unit::ms, 1, 250, 8 };
    ParamDef knobDef (int fx, int i) { return i == 4 ? fadeDef : fxDefs()[(size_t) fx].params[(size_t) i]; }
    float knobValue (const Region& r, int i) { return i == 4 ? r.fadeMs : r.p[(size_t) i]; }
    void setKnobValue (Region& r, int i, float v) { if (i == 4) r.fadeMs = v; else r.p[(size_t) i] = v; }
    Colour fxColour (int fx) { return Colour (fxDefs()[(size_t) fx].colour); }
}

//==============================================================================
PixelButton::PixelButton (const String& t, const Image& i, Colour a, bool only) : Button (t), icon (i), accent (a), iconOnly (only)
{
    setTitle (t);
}

void PixelButton::paintButton (Graphics& g, bool over, bool down)
{
    const bool on = getToggleState();
    const auto r = getLocalBounds();
    g.beginTransparencyLayer (isEnabled() ? 1.0f : 0.4f);
    box (g, r, on ? panel.interpolatedWith (accent, 0.28f) : (down ? deep : panel), on ? accent : (over ? ink : border));
    g.setImageResamplingQuality (Graphics::lowResamplingQuality);
    const bool compact = getHeight() < 30;
    const int s = ! icon.isValid() ? 0 : compact ? 24 : jmin (36, getHeight() - 8);
    if (icon.isValid()) g.drawImage (icon, Rectangle<int> (iconOnly ? (getWidth() - s) / 2 : 6, (getHeight() - s) / 2, s, s).toFloat());
    if (! iconOnly)
    {
        g.setColour (ink); g.setFont (mono (compact ? 16.0f : 18.0f));
        if (icon.isValid()) g.drawText (getName(), r.withTrimmedLeft (s + (compact ? 14 : 10)).withTrimmedRight (4), Justification::centredLeft, false);
        else g.drawText (getName(), r, Justification::centred, false);
    }
    g.endTransparencyLayer();
}

void PixelButton::mouseDrag (const MouseEvent& e)
{
    if (onDragOut && isEnabled() && ! draggedOut && e.getDistanceFromDragStart() > 10)
    {
        draggedOut = true;
        setState (buttonNormal);
        onDragOut();
        return;
    }
    if (! draggedOut) Button::mouseDrag (e);
}

PixelKnobLook::PixelKnobLook() : atlas (asset ("knob_atlas.png")) {}

void PixelKnobLook::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider&)
{
    const int f = jlimit (0, 30, roundToInt (pos * 30.0f)), s = jmin (w, h);
    g.setImageResamplingQuality (Graphics::lowResamplingQuality);
    g.drawImage (atlas, x + (w - s) / 2, y + (h - s) / 2, s, s, (f % 8) * 32, (f / 8) * 32, 32, 32);
}

//============================================================================== Timeline
static constexpr double snapBeats[] { 0.0, 1.0, 0.5, 0.25, 0.125 };
static const char* const snapNames[] { "OFF", "1/4", "1/8", "1/16", "1/32" };
static constexpr int peakSize = 256;

TimelineView::TimelineView (ArdoProcessor& p) : proc (p)
{
    setWantsKeyboardFocus (true);
    setTitle ("Timeline");
    setSize (872, 298);
    fit();
}

String TimelineView::snapName() const { return snapNames[snapIndex]; }
void TimelineView::cycleSnap() { snapIndex = (snapIndex + 1) % (int) std::size (snapBeats); }

double TimelineView::beatToTime (double beat) const { return (beat - proc.meters.beatOffset) * 60.0 / proc.projectBpm(); }

double TimelineView::snapped (double t) const
{
    const double grid = snapBeats[snapIndex];
    if (grid <= 0) return t;
    const double beat = t * proc.projectBpm() / 60.0 + proc.meters.beatOffset;
    return beatToTime (std::round (beat / grid) * grid);
}

void TimelineView::fit()
{
    const auto c = proc.getCapture();
    if (c != nullptr && c->length > 0) { viewStart = c->startSeconds(); viewLength = jmax (0.5, c->seconds()); }
    else { viewStart = 0; viewLength = 16; }
    repaint();
}

void TimelineView::zoom (double factor, double around)
{
    const double k = (around - viewStart) / viewLength;
    viewLength = jlimit (0.05, ArdoProcessor::maxCaptureSeconds * 1.2, viewLength * factor);
    viewStart = jmax (0.0, around - k * viewLength);
    repaint();
}

void TimelineView::updatePeaks (const Capture& c)
{
    if (peakVersion != proc.getCaptureVersion()) { peaks.clear(); peakVersion = proc.getCaptureVersion(); }
    const int len = c.length.load (std::memory_order_acquire);
    const int total = proc.isRecording() ? len / peakSize : (len + peakSize - 1) / peakSize;
    peaks.reserve ((size_t) total);
    for (int b = (int) peaks.size(); b < total; ++b)
    {
        const int at = b * peakSize, n = jmin (peakSize, len - at);
        peaks.push_back (FloatVectorOperations::findMinAndMax (c.audio.getReadPointer (0, at), n)
                             .getUnionWith (FloatVectorOperations::findMinAndMax (c.audio.getReadPointer (1, at), n)));
    }
}

void TimelineView::refresh()
{
    const bool rec = proc.isRecording();
    const auto c = proc.getCapture();
    if (c != nullptr)
    {
        updatePeaks (*c);
        if (rec && c->length > 0) { viewStart = c->startSeconds(); viewLength = jmax (8.0, c->seconds() * 1.15); }
    }
    if (wasRecording && ! rec) fit();
    wasRecording = rec;
    repaint();
}

void TimelineView::select (int id)
{
    selected = id;
    if (onSelectionChanged) onSelectionChanged();
    repaint();
}

bool TimelineView::deleteSelected()
{
    auto r = proc.getRegions();
    if (std::erase_if (r, [this] (auto& x) { return x.id == selected; }) == 0) return false;
    proc.setRegions (r, true);
    select (0);
    return true;
}

// Aplica el gesto en curso sobre una copia: sirve para dibujarlo y para confirmarlo.
void TimelineView::preview (Regions& v) const
{
    const double a = jmin (dragA, dragB), b = jmax (dragA, dragB);
    if (! moved) return;
    if (drag == Drag::erase) RegionOps::carve (v, a, b);
    else if (drag == Drag::paint) { Region r = brush; r.id = 0; r.start = a; r.end = b; RegionOps::place (v, r); }
    else if (drag == Drag::move || drag == Drag::left || drag == Drag::right)
    {
        Region r = original;
        const double delta = dragB - dragA;
        if (drag == Drag::move)
        {
            const double s = jmax (0.0, snapped (original.start + delta));
            r.start = s; r.end = s + original.length();
        }
        else if (drag == Drag::left)  r.start = jlimit (0.0, original.end - RegionOps::minLength, snapped (original.start + delta));
        else                          r.end = jmax (original.start + RegionOps::minLength, snapped (original.end + delta));
        RegionOps::place (v, r);
    }
}

void TimelineView::gestureStart (Point<float> p, bool erase)
{
    drag = Drag::none; moved = false; downX = p.x;
    const double t = timeOf (p.x);
    if (p.y < rulerHeight) { drag = Drag::ruler; cursor = jmax (0.0, t); proc.setPreviewPosition (cursor); repaint(); return; }

    const auto c = proc.getCapture();
    const auto regions = proc.getRegions();
    const Region* hit = nullptr;
    for (auto& r : regions) if (t >= r.start && t < r.end) hit = &r;

    if (tool == Tool::split && ! erase)
    {
        if (hit != nullptr) { auto v = regions; if (const int id = RegionOps::split (v, hit->id, snapIndex > 0 ? snapped (t) : t)) { proc.setRegions (v, true); select (id); } }
        return;
    }
    if (tool == Tool::select && ! erase)
    {
        const float edge = 7.0f;
        for (auto& r : regions)
        {
            if (std::abs (p.x - xOf (r.start)) < edge) { hit = &r; drag = Drag::left; }
            else if (std::abs (p.x - xOf (r.end)) < edge) { hit = &r; drag = Drag::right; }
        }
        select (hit != nullptr ? hit->id : 0);
        if (hit == nullptr) return;
        original = *hit;
        if (drag == Drag::none) drag = Drag::move;
        dragA = dragB = t;
        return;
    }
    if (c == nullptr || c->length == 0) return;
    original = hit != nullptr ? *hit : Region();
    drag = erase || tool == Tool::eraser ? Drag::erase : Drag::paint;
    const double lo = c->startSeconds(), hi = lo + c->seconds();
    dragA = dragB = jlimit (lo, hi, snapped (t));
}

void TimelineView::gestureMove (Point<float> p)
{
    if (drag == Drag::none) return;
    if (std::abs (p.x - downX) > 3.0f) moved = true;
    double t = timeOf (jlimit (0.0f, (float) getWidth(), p.x));
    if (drag == Drag::ruler) { cursor = jmax (0.0, t); proc.setPreviewPosition (cursor); }
    else if (drag == Drag::paint || drag == Drag::erase)
    {
        if (const auto c = proc.getCapture()) t = jlimit (c->startSeconds(), c->startSeconds() + c->seconds(), snapped (t));
        dragB = t;
    }
    else dragB = t;
    repaint();
}

void TimelineView::gestureEnd()
{
    const auto done = drag;
    const auto before = proc.getRegions();
    auto v = before;
    if (moved && done != Drag::none && done != Drag::ruler)
    {
        preview (v);
        proc.setRegions (v, true);
        if (done == Drag::paint)
        {
            int id = 0;
            const double mid = (dragA + dragB) * 0.5;
            for (auto& r : v) if (mid >= r.start && mid < r.end) id = r.id;
            select (id);
        }
        else if (done == Drag::erase) select (0);
    }
    else if (! moved && done == Drag::erase && original.id != 0)      // clic con la goma: borra la zona
    {
        std::erase_if (v, [this] (auto& r) { return r.id == original.id; });
        proc.setRegions (v, true);
        select (0);
    }
    else if (! moved && done == Drag::paint) select (original.id);    // clic con el pincel: selecciona
    drag = Drag::none; moved = false;
    repaint();
}

void TimelineView::mouseDown (const MouseEvent& e) { grabKeyboardFocus(); gestureStart (e.position, e.mods.isRightButtonDown()); }

void TimelineView::mouseMove (const MouseEvent& e)
{
    auto cursorType = e.position.y < rulerHeight ? MouseCursor::PointingHandCursor : MouseCursor::CrosshairCursor;
    if (tool == Tool::select && e.position.y >= rulerHeight)
    {
        cursorType = MouseCursor::NormalCursor;
        for (auto& r : proc.getRegions())
            if (std::abs (e.position.x - xOf (r.start)) < 7 || std::abs (e.position.x - xOf (r.end)) < 7) cursorType = MouseCursor::LeftRightResizeCursor;
    }
    setMouseCursor (cursorType);
}

void TimelineView::mouseDoubleClick (const MouseEvent& e) { if (e.position.y < rulerHeight) fit(); }

void TimelineView::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
    {
        const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
        viewStart = jmax (0.0, viewStart - d * viewLength * 0.5);
        repaint();
    }
    else zoom (std::pow (2.0, -w.deltaY * 2.0), timeOf (e.position.x));
}

bool TimelineView::keyPressed (const KeyPress& k)
{
    if (k == KeyPress::deleteKey || k == KeyPress::backspaceKey) return deleteSelected();
    if (k == KeyPress::escapeKey) { drag = Drag::none; moved = false; repaint(); return true; }
    if (k == KeyPress ('z', ModifierKeys::commandModifier, 0)) return proc.undo();
    if (k == KeyPress ('y', ModifierKeys::commandModifier, 0)) return proc.redo();
    return false;
}

void TimelineView::paint (Graphics& g)
{
    const int w = getWidth(), h = getHeight(), mid = rulerHeight + (h - rulerHeight) / 2 + 8;
    g.fillAll (deep);
    box (g, { 0, 0, w, rulerHeight }, panel);

    // Grilla: elige el paso segun el zoom
    const double beatPx = 60.0 / proc.projectBpm() / viewLength * w;
    double step = 0.25;
    for (double s : { 0.25, 0.5, 1.0, 4.0, 8.0, 16.0, 32.0, 64.0, 128.0 }) { step = s; if (s * beatPx >= 26.0) break; }
    const double firstBeat = viewStart * proc.projectBpm() / 60.0 + proc.meters.beatOffset;
    const double labelStep = jmax (4.0, step * (step >= 4.0 && step * beatPx < 52.0 ? 2.0 : 1.0));
    for (double b = std::ceil (firstBeat / step) * step; ; b += step)
    {
        const float x = xOf (beatToTime (b));
        if (x > (float) w) break;
        const bool bar = std::abs (std::remainder (b, 4.0)) < 1.0e-6;
        g.setColour (bar ? Colour (0xff2c2c36) : Colour (0xff18181e));
        g.fillRect (x, (float) rulerHeight, 2.0f, (float) (h - rulerHeight));
        if (std::abs (std::remainder (b, labelStep)) < 1.0e-6)
            text (g, String (roundToInt (b / 4.0) + 1), (int) x + 6, 9, 60, dim, 18.0f);
    }

    auto regions = proc.getRegions();
    preview (regions);
    for (auto& r : regions)
    {
        const auto area = Rectangle<float>::leftTopRightBottom (xOf (r.start), (float) rulerHeight + 2, xOf (r.end), (float) h);
        if (! area.intersects (getLocalBounds().toFloat())) continue;
        g.setColour (deep.interpolatedWith (fxColour (r.fx), 0.18f)); g.fillRect (area);
    }

    const auto c = proc.getCapture();
    if (c != nullptr && c->length > 0)
    {
        const float half = (float) (h - rulerHeight) * 0.42f;
        size_t k = 0;
        const int len = c->length.load();
        for (int x = 0; x < w; ++x)
        {
            const double t = timeOf ((float) x);
            const double s0 = t * c->sampleRate - (double) c->origin, s1 = timeOf ((float) x + 1) * c->sampleRate - (double) c->origin;
            if (s1 <= 0 || s0 >= len) continue;
            const int a = jmax (0, (int) s0), b = jlimit (a + 1, len, (int) std::ceil (s1));
            Range<float> range;
            if (b - a < peakSize * 2)
                range = FloatVectorOperations::findMinAndMax (c->audio.getReadPointer (0, jmin (a, len - 1)), jmax (1, jmin (b, len) - a));
            else
            {
                bool first = true;
                for (int p = a / peakSize; p <= (b - 1) / peakSize && p < (int) peaks.size(); ++p)
                    { range = first ? peaks[(size_t) p] : range.getUnionWith (peaks[(size_t) p]); first = false; }
            }
            while (k < regions.size() && regions[k].end <= t) ++k;
            g.setColour (k < regions.size() && t >= regions[k].start ? fxColour (regions[k].fx) : Colour (0xff7d8096));
            const float top = jlimit (-1.0f, 1.0f, range.getEnd()) * half, bottom = jlimit (-1.0f, 1.0f, range.getStart()) * half;
            g.fillRect ((float) x, (float) mid - top, 1.0f, jmax (1.0f, top - bottom));
        }
    }
    else
    {
        const bool rec = proc.isRecording();
        text (g, rec ? "LISTO PARA GRABAR: DALE PLAY EN FL STUDIO" : "1. TOCA REC    2. DALE PLAY EN FL    3. PINTA SOBRE LA ONDA",
              0, mid - 12, w, rec ? red : dim, 19.0f, Justification::centred);
    }

    for (auto& r : regions)
    {
        const auto area = Rectangle<float>::leftTopRightBottom (xOf (r.start), (float) rulerHeight + 2, xOf (r.end), (float) h);
        if (! area.intersects (getLocalBounds().toFloat())) continue;
        const auto col = fxColour (r.fx);
        const bool sel = r.id == selected;
        g.setColour (col); g.fillRect (area.withHeight (22.0f));
        g.setColour (sel ? ink : col); g.drawRect (area, sel ? 3.0f : 2.0f);
        g.saveState();
        g.reduceClipRegion (area.toNearestInt());
        text (g, fxDefs()[(size_t) r.fx].name, (int) area.getX() + 6, rulerHeight + 1, 140, Colours::black, 16.0f);
        g.restoreState();
    }

    if (cursor >= 0) { g.setColour (toxic.withAlpha (0.8f)); g.fillRect (xOf (cursor), (float) rulerHeight, 1.0f, (float) h); }
    const float px = xOf (proc.meters.seconds);
    if (px >= 0 && px <= (float) w)
    {
        g.setColour (ink); g.fillRect (px - 1.0f, (float) rulerHeight - 8.0f, 2.0f, (float) h);
        Path tri; tri.addTriangle (px - 8, (float) rulerHeight - 16, px + 8, (float) rulerHeight - 16, px, (float) rulerHeight - 4); g.fillPath (tri);
    }
}

//============================================================================== Canvas
ArdoCanvas::ArdoCanvas (ArdoProcessor& p)
    : timeline (p), proc (p), logo (asset ("logo.png")), mascot (asset ("mascot_atlas.png")), scanlines (asset ("scanlines.png"))
{
    auto add = [&] (OwnedArray<PixelButton>& list, const String& name, const String& icon, Rectangle<int> r, Colour c, const String& tip, bool iconOnly = false)
    {
        auto* b = list.add (new PixelButton (name, asset (icon), c, iconOnly));
        b->setBounds (r); b->setTooltip (tip); b->setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
        return b;
    };
    const String later ("Disponible en una proxima version");

    rec   = add (buttons, "REC",  "record.png", { 18, 64, 86, 48 },  red,   "Graba la voz: toca REC y dale play en FL. Reemplaza la grabacion anterior; las zonas pintadas quedan");
    play  = add (buttons, "PLAY", "play.png",   { 110, 64, 94, 48 }, toxic, "Escucha lo grabado con los efectos, con FL detenido. Clic en la regla elige desde donde");
    stopB = add (buttons, "STOP", "stop.png",   { 210, 64, 94, 48 }, ink,   "Corta la grabacion o la escucha");
    undoB = add (buttons, "UNDO", "undo.png",   { 310, 64, 94, 48 }, ink,   "Deshacer");
    redoB = add (buttons, "REDO", "redo.png",   { 410, 64, 94, 48 }, ink,   "Rehacer");
    bypassButton = add (buttons, "BYPASS", "bypass.png", { 660, 64, 122, 48 }, red, "Deja pasar el audio sin cambios");
    bypassButton->setClickingTogglesState (true);
    exportB = add (buttons, "EXPORT", "export.png", { 788, 64, 122, 48 }, toxic, "Clic: guardar un WAV con los efectos. Arrastrar: soltarlo directo en la Playlist de FL");
    exportB->onPress = [this] { exportDialog(); };
    exportB->onDragOut = [this] { dragOut(); };
    add (buttons, "IMPORT", "import.png", { 916, 64, 122, 48 }, Colour (0xffa78bfa), "Cargar un audio para pintarlo sin grabar. Tambien podes soltar el archivo aca")->onPress = [this] { importDialog(); };
    presetB = add (buttons, "PRESETS", {}, { 730, 519, 100, 28 }, toxic, "Sonidos listos: Demon, Angel, Telefono y mas");
    presetB->onPress = [this] { showPresets(); };
    add (buttons, "SETTINGS", "settings.png", { 1044, 64, 138, 48 }, ink, later)->setEnabled (false);

    rec->onClick   = [this] { if (proc.isRecording()) proc.stop(); else { proc.startRecording(); timeline.cursor = -1; } };
    play->onClick  = [this] { if (timeline.cursor >= 0) proc.setPreviewPosition (timeline.cursor); proc.startPreview(); };
    stopB->onClick = [this] { proc.stop(); };
    undoB->onClick = [this] { proc.undo(); };
    redoB->onClick = [this] { proc.redo(); };

    const char* toolIcons[] { "select", "brush", "eraser", "split" };
    const char* toolTips[] { "Seleccionar: mover zonas o estirar sus bordes", "Pincel: arrastra sobre la onda para pintar el efecto",
                             "Goma: arrastra para borrar, o clic en una zona. Tambien con el boton derecho", "Cortar una zona en dos" };
    for (int i = 0; i < 4; ++i)
    {
        tools[(size_t) i] = add (buttons, toolIcons[i], String (toolIcons[i]) + ".png", { 864 + i * 46, 130, 42, 42 }, toxic, toolTips[i], true);
        tools[(size_t) i]->onClick = [this, i] { setTool ((Tool) i); };
    }
    snapB = add (buttons, "snap", "snap.png", { 1048, 130, 42, 42 }, toxic, "Iman a la grilla: OFF, 1/4, 1/8, 1/16, 1/32", true);
    snapB->onClick = [this] { timeline.cycleSnap(); snapB->setToggleState (timeline.snapName() != "OFF", dontSendNotification); repaint (300, 126, 560, 48); };
    snapB->setToggleState (true, dontSendNotification);
    add (buttons, "zoom in", "zoom_in.png", { 1094, 130, 42, 42 }, toxic, "Acercar. Tambien con la rueda del mouse", true)->onClick = [this] { timeline.zoomCentre (0.5); };
    add (buttons, "zoom out", "zoom_out.png", { 1140, 130, 42, 42 }, toxic, "Alejar. Doble clic en la regla: ver todo", true)->onClick = [this] { timeline.zoomCentre (2.0); };

    for (int i = 0; i < numFx; ++i)
    {
        const auto& d = fxDefs()[(size_t) i];
        brushes[(size_t) i] = RegionOps::make (i);
        add (effects, d.name, d.icon, { 18, 166 + i * 27, 258, 26 }, Colour (d.colour), "Elegir este efecto para el pincel")
            ->onClick = [this, i] { chooseFx (i); };
    }

    performanceButton = add (buttons, "PERFORMANCE", "performance.png", { 790, 710, 176, 38 }, toxic, "Apaga animaciones y decoracion para ahorrar CPU");
    performanceButton->setClickingTogglesState (true);
    performanceButton->onClick = [this] { repaint(); };

    auto setUpKnob = [this] (Slider& s, Rectangle<int> r)
    {
        s.setLookAndFeel (&knobLook);
        s.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        s.setBounds (r); s.setWantsKeyboardFocus (false);
        addAndMakeVisible (s);
    };
    for (int i = 0; i < 5; ++i)
    {
        auto* s = knobs.add (new Slider());
        setUpKnob (*s, { 332 + i * 102, 556, 68, 68 });
        s->onDragStart = [this] { if (showingRegion) proc.beginEdit(); };
        s->onValueChange = [this, i] { knobMoved (i); };
    }
    setUpKnob (output, { 864, 556, 68, 68 });
    output.setTitle ("Output Gain");
    output.setTooltip ("Volumen de salida. Doble clic: 0 dB");
    output.setDoubleClickReturnValue (true, 0.0);
    output.onValueChange = [this] { repaint (inspector); };
    outputAttachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.state, "output", output);
    bypassAttachment = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.state, "bypass", *bypassButton);

    timeline.setTopLeftPosition (310, 176);
    timeline.onSelectionChanged = [this] { loadKnobs(); };
    addAndMakeVisible (timeline);

    setTool (Tool::brush);
    chooseFx (fxReverse);
    setSize (W, H);
    startTimerHz (20);
}

ArdoCanvas::~ArdoCanvas()
{
    for (auto* s : knobs) s->setLookAndFeel (nullptr);
    output.setLookAndFeel (nullptr);
}

void ArdoCanvas::setTool (Tool t)
{
    timeline.tool = t;
    for (int i = 0; i < 4; ++i) tools[(size_t) i]->setToggleState (i == (int) t, dontSendNotification);
}

void ArdoCanvas::chooseFx (int fx)
{
    timeline.brush = brushes[(size_t) fx];
    if (timeline.tool != Tool::brush) setTool (Tool::brush);
    timeline.select (0);
}

void ArdoCanvas::loadKnobs()
{
    shown = timeline.brush; showingRegion = false;
    for (auto& r : proc.getRegions()) if (r.id == timeline.selected && r.id != 0) { shown = r; showingRegion = true; }
    for (int i = 0; i < 5; ++i)
    {
        const auto d = knobDef (shown.fx, i);
        auto& s = *knobs[i];
        s.setVisible (d.name != nullptr);
        if (d.name == nullptr) continue;
        const bool steps = d.unit == Unit::division || d.unit == Unit::mode || d.unit == Unit::semitones || d.unit == Unit::bits || d.unit == Unit::integer;
        NormalisableRange<double> range (d.min, d.max, steps || d.unit == Unit::percent ? 1.0 : 0.01);
        if (d.unit == Unit::hz || d.unit == Unit::slowHz) range.setSkewForCentre (std::sqrt ((double) d.min * d.max));
        else if (d.unit == Unit::ms) range.setSkewForCentre ((double) d.min + (d.max - d.min) * 0.2);
        const float v = knobValue (shown, i);        // setNormalisableRange puede recortar el valor anterior
        const auto callback = std::exchange (s.onValueChange, nullptr);
        s.setNormalisableRange (range);
        s.setDoubleClickReturnValue (true, d.def);
        s.setValue (v, dontSendNotification);
        s.onValueChange = callback;
        s.setTitle (d.name); s.setTooltip (String (d.name) + ". Doble clic: valor inicial");
    }
    for (int i = 0; i < numFx; ++i) effects[i]->setToggleState (i == shown.fx, dontSendNotification);
    repaint (inspector);
}

void ArdoCanvas::knobMoved (int i)
{
    const float v = (float) knobs[i]->getValue();
    setKnobValue (shown, i, v);
    auto& b = brushes[(size_t) shown.fx];            // el pincel recuerda el ultimo ajuste
    setKnobValue (b, i, v);
    if (timeline.brush.fx == shown.fx) timeline.brush = b;
    if (showingRegion)
    {
        auto all = proc.getRegions();
        for (auto& r : all) if (r.id == timeline.selected) setKnobValue (r, i, v);
        proc.setRegions (all, false);
        seenRegions = proc.getRegionsVersion();
    }
    repaint (inspector);
}

//============================================================================== presets y archivos
void ArdoCanvas::applyPreset (int index)
{
    const auto& preset = presets()[(size_t) index];
    Region r = RegionOps::make (preset.fx);
    r.p = preset.p; r.fadeMs = preset.fadeMs;
    brushes[(size_t) preset.fx] = r;
    timeline.brush = r;
    if (showingRegion)                       // cambia la zona seleccionada, conservando su lugar
    {
        auto all = proc.getRegions();
        for (auto& x : all) if (x.id == timeline.selected) { x.fx = r.fx; x.p = r.p; x.fadeMs = r.fadeMs; }
        proc.setRegions (all, true);
        seenRegions = proc.getRegionsVersion();
    }
    else setTool (Tool::brush);
    loadKnobs();
}

void ArdoCanvas::showPresets()
{
    PopupMenu m;
    m.addSectionHeader (showingRegion ? "Aplicar a la zona" : "Cargar en el pincel");
    for (int i = 0; i < (int) presets().size(); ++i)
        m.addItem (PopupMenu::Item (presets()[(size_t) i].name).setID (i + 1).setColour (fxColour (presets()[(size_t) i].fx).brighter (0.2f)));
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (presetB),
                     [safe = SafePointer<ArdoCanvas> (this)] (int id) { if (safe != nullptr && id > 0) safe->applyPreset (id - 1); });
}

void ArdoCanvas::finished (const String& error, const String& ok)
{
    noticeIsError = error.isNotEmpty();
    notice = noticeIsError ? error : ok;
    noticeHold = 100;
    if (! noticeIsError) successHold = 60;
    repaint (300, 706, 480, 46);
}

void ArdoCanvas::importNow (const File& f)
{
    const auto error = proc.importFile (f, jmax (0.0, timeline.cursor));
    if (error.isEmpty()) timeline.fit();
    finished (error, "IMPORTADO: " + f.getFileName());
}

void ArdoCanvas::importDialog()
{
    chooser = std::make_unique<FileChooser> ("Importar audio", File::getSpecialLocation (File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
        [safe = SafePointer<ArdoCanvas> (this)] (const FileChooser& c) { if (safe != nullptr && c.getResult().existsAsFile()) safe->importNow (c.getResult()); });
}

static File exportFolder() { return File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("efectARDOPOLIS"); }
static String exportName() { return "efectARDOPOLIS_" + Time::getCurrentTime().formatted ("%Y%m%d_%H%M%S") + ".wav"; }

void ArdoCanvas::exportDialog()
{
    chooser = std::make_unique<FileChooser> ("Exportar con efectos", File::getSpecialLocation (File::userMusicDirectory).getChildFile (exportName()), "*.wav");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
        [safe = SafePointer<ArdoCanvas> (this)] (const FileChooser& c)
        {
            if (safe == nullptr || c.getResult() == File()) return;
            const auto f = c.getResult().withFileExtension ("wav");
            safe->finished (safe->proc.exportFile (f), "EXPORTADO: " + f.getFileName());
        });
}

void ArdoCanvas::dragOut()
{
    // FL usa el archivo desde donde esta, por eso queda guardado en Documentos.
    const auto f = exportFolder().getChildFile (exportName());
    exportFolder().createDirectory();
    const auto error = proc.exportFile (f);
    finished (error, "GUARDADO EN DOCUMENTOS/efectARDOPOLIS");
    if (error.isEmpty()) DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
}

bool ArdoCanvas::isInterestedInFileDrag (const StringArray& files)
{
    return files.size() == 1 && File (files[0]).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg");
}
void ArdoCanvas::filesDropped (const StringArray& files, int, int) { importNow (File (files[0])); }

void ArdoCanvas::refresh()
{
    ++frame;
    if (successHold > 0) --successHold;
    if (noticeHold > 0 && --noticeHold == 0) repaint (300, 706, 480, 46);
    for (size_t i = 0; i < 2; ++i)
    {
        const float p = proc.meters.peak[i].exchange (0.0f);
        level[i] = jmax (p, level[i] * 0.82f);
        if (p > 1.0f) clipHold = 30;
    }
    if (clipHold > 0) --clipHold;

    if (seenRegions != proc.getRegionsVersion())     // deshacer, rehacer o proyecto recien abierto
    {
        seenRegions = proc.getRegionsVersion();
        const auto regions = proc.getRegions();
        if (std::none_of (regions.begin(), regions.end(), [this] (auto& r) { return r.id == timeline.selected; })) timeline.selected = 0;
        loadKnobs();
    }

    const bool recording = proc.isRecording();
    playing = proc.meters.playing;
    const double newBpm = proc.meters.bpm;
    if (! approximatelyEqual (newBpm, bpm)) { bpm = newBpm; repaint (510, 60, 146, 56); }
    seconds = proc.meters.seconds;
    const auto c = proc.getCapture();
    const bool has = c != nullptr && c->length > 0;
    rec->setToggleState (recording, dontSendNotification);
    play->setToggleState (proc.isPreviewing(), dontSendNotification);
    play->setEnabled (has && ! playing && ! recording);
    stopB->setEnabled (recording || proc.isPreviewing());
    exportB->setEnabled (has && ! recording);
    undoB->setEnabled (proc.canUndo()); redoB->setEnabled (proc.canRedo());

    const String s = recording ? (playing ? "RECORDING" : "WAITING FOR PLAY") : proc.isPreviewing() ? "PREVIEW" : playing ? "PLAYING" : "READY";
    if (s != status) { status = s; repaint (300, 706, 300, 46); }
    timeline.refresh();
    repaint (300, 474, 892, 30);
    repaint (signalArea);
}

void ArdoCanvas::drawMascot (Graphics& g)
{
    const bool still = performanceButton->getToggleState();
    int row = 0; const char* name = "IDLE";
    const int fx = proc.meters.activeFx;
    if (clipHold > 0)                                        { row = 7; name = "CLIPPING"; }
    else if (successHold > 0)                                { row = 9; name = "DONE"; }
    else if (bypassButton->getToggleState())                 { row = 8; name = "BYPASS"; }
    else if (fx == fxDistortion || fx == fxBitcrusher)       { row = 2; name = fxDefs()[(size_t) fx].name; }
    else if (fx == fxReverse)                                { row = 3; name = "REVERSE"; }
    else if (fx == fxFilter)                                 { row = 4; name = "FILTER"; }
    else if (fx == fxTapeStop)                               { row = 5; name = "TAPE STOP"; }
    else if (fx == fxPitch || fx == fxFormant)               { row = proc.meters.pitchUp ? 4 : 5; name = fxDefs()[(size_t) fx].name; }
    else if (fx == fxStutter || fx == fxGate || fx == fxGlitch || fx == fxFreeze)                { row = 6; name = fxDefs()[(size_t) fx].name; }
    else if (playing || proc.isPreviewing())                 { row = 1; name = fx >= 0 ? fxDefs()[(size_t) fx].name : "PLAYING"; }

    const int f = still ? 0 : (frame / 2) % 6;
    g.setImageResamplingQuality (Graphics::lowResamplingQuality);
    g.drawImage (mascot, 984, 545, 128, 128, f * 128, row * 128, 128, 128);
    text (g, name, 968, 674, 160, clipHold > 0 ? red : dim, 17.0f);
}

void ArdoCanvas::drawMeters (Graphics& g)
{
    constexpr int segments = 13;
    for (int ch = 0; ch < 2; ++ch)
    {
        const float db = Decibels::gainToDecibels (level[(size_t) ch], -60.0f);
        for (int s = 0; s < segments; ++s)
        {
            const Colour c = s == segments - 1 ? red : s >= segments - 3 ? Colour (0xfffbbf24) : toxic;
            g.setColour (db >= -36.0f + 3.0f * (float) s ? c : Colour (0xff202026));
            g.fillRect (1144 + ch * 18, 654 - s * 8, 13, 6);
        }
    }
}

void ArdoCanvas::paint (Graphics& g)
{
    g.fillAll (bg);
    box (g, { 8, 8, 1184, 42 }, panel);
    g.setImageResamplingQuality (Graphics::lowResamplingQuality);
    g.drawImage (logo, 18, 9, 330, 40, 0, 0, logo.getWidth(), logo.getHeight());
    text (g, "VST3 / " ARDO_VERSION, 1000, 17, 180, dim, 18.0f, Justification::centredRight);

    box (g, { 8, 57, 1184, 62 }, deep);
    text (g, bpm > 0.0 ? String (bpm, 1) + " BPM" : String ("-- BPM"), 512, 76, 140, toxic, 19.0f, Justification::centred);

    box (g, { 8, 126, 286, 574 }, deep);
    text (g, "EFFECTS", 18, 136, 120, toxic);
    text (g, "ELEGI Y PINTA", 18, 664, 260, dim, 17.0f);

    box (g, { 300, 126, 892, 378 }, deep);
    text (g, "TIMELINE", 312, 136, 160, toxic);
    text (g, "SNAP " + timeline.snapName(), 470, 136, 160, dim, 18.0f);
    text (g, clock (seconds), 312, 477, 200, dim, 18.0f);
    if (const auto c = proc.getCapture(); c != nullptr && c->length > 0)
        text (g, (proc.isRecording() ? "REC " : "CAPTURED ") + clock (c->seconds(), false) + " / 02:00", 860, 477, 320,
              proc.isRecording() ? red : toxic, 18.0f, Justification::centredRight);

    box (g, inspector, panel);
    text (g, fxDefs()[(size_t) shown.fx].name, 314, 521, 180, fxColour (shown.fx));
    text (g, showingRegion ? clock (shown.start) + " - " + clock (shown.end) : String ("AJUSTE DEL PINCEL"), 480, 521, 245, dim, 17.0f);
    for (int i = 0; i < 5; ++i)
        if (const auto d = knobDef (shown.fx, i); d.name != nullptr)
        {
            text (g, d.name, 316 + i * 102, 630, 100, dim, 17.0f, Justification::centred);
            text (g, valueText (d.unit, knobValue (shown, i)), 316 + i * 102, 654, 100, ink, 17.0f, Justification::centred);
        }
    g.setColour (border); g.fillRect (840, 521, 2, 168);
    text (g, "OUTPUT", 848, 521, 100, ink, 18.0f, Justification::centred);
    text (g, "GAIN", 848, 630, 100, dim, 17.0f, Justification::centred);
    text (g, String (output.getValue(), 1) + "DB", 848, 654, 100, ink, 17.0f, Justification::centred);

    box (g, signalArea, deep);
    text (g, "SIGNAL", 968, 521, 120, toxic);
    drawMascot (g);
    drawMeters (g);

    box (g, { 8, 706, 1184, 46 }, panel);
    const double sr = proc.getSampleRate();
    text (g, (sr > 0 ? String (sr / 1000.0, 1) + " KHZ / " : String()) + (proc.getMainBusNumInputChannels() == 1 ? "MONO" : "STEREO"), 20, 717, 270, dim, 18.0f);
    if (noticeHold > 0) text (g, notice, 312, 717, 470, noticeIsError ? red : toxic, 17.0f);
    else text (g, status, 312, 717, 260, proc.isRecording() ? red : toxic, 18.0f);
    text (g, "VST3 X64", 1040, 717, 140, dim, 18.0f, Justification::centredRight);

    if (! performanceButton->getToggleState())
    {
        g.setTiledImageFill (scanlines, 0, 0, 0.25f);
        g.fillRect (signalArea.reduced (2));
    }
}

//==============================================================================
ArdoEditor::ArdoEditor (ArdoProcessor& p) : AudioProcessorEditor (p), canvas (p)
{
    addAndMakeVisible (canvas);
    setResizable (true, true);
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio ((double) ArdoCanvas::W / ArdoCanvas::H);
        c->setSizeLimits (800, 507, 2400, 1520);
    }
    setSize (960, 608);
}

void ArdoEditor::resized()
{
    canvas.setTransform (AffineTransform::scale ((float) getWidth() / ArdoCanvas::W, (float) getHeight() / ArdoCanvas::H));
}
