#include "Displays.h"

using namespace juce;

void drawDisplayBackground (Graphics& g, Rectangle<float> b, int vLines, int hLines)
{
    CustomLookAndFeel::drawInsetBox (g, b, 3.0f);
    auto inner = b.reduced (1.0f);
    g.setColour (Colours::white.withAlpha (0.035f));
    for (int i = 1; i < vLines; ++i)
        g.drawVerticalLine ((int) (inner.getX() + inner.getWidth() * (float) i / (float) vLines), inner.getY(), inner.getBottom());
    for (int i = 1; i < hLines; ++i)
        g.drawHorizontalLine ((int) (inner.getY() + inner.getHeight() * (float) i / (float) hLines), inner.getX(), inner.getRight());
}

//==============================================================================
// WaveDisplay
//==============================================================================
void WaveDisplay::setData (const std::vector<float>& samples)
{
    data = samples;
    message.clear();
    repaint();
}

void WaveDisplay::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    drawDisplayBackground (g, b, 4, 2);
    auto area = b.reduced (3.0f, 6.0f);
    const float mid = area.getCentreY();

    g.setColour (Colours::white.withAlpha (0.12f));
    g.drawHorizontalLine ((int) mid, area.getX(), area.getRight());

    if (! message.isEmpty() || data.empty())
    {
        g.setFont (CustomLookAndFeel::uiFont (11.0f));
        g.setColour (VirusColours::dimText);
        g.drawText (message.isEmpty() ? String ("rendering...") : message, area, Justification::centred);
        return;
    }

    // hit marker (where the kick lands)
    const float hitX = area.getX() + 2.0f;
    g.setColour (VirusColours::lightGrey.withAlpha (0.55f));
    g.drawVerticalLine ((int) hitX, b.getY() + 2.0f, b.getBottom() - 2.0f);

    float pk = 0.0f;
    for (float v : data) pk = jmax (pk, std::abs (v));
    const float scale = 1.0f / jmax (0.2f, pk);

    const int w = jmax (1, (int) area.getWidth());
    Path fill;
    std::vector<float> top ((size_t) w), bot ((size_t) w);
    for (int x = 0; x < w; ++x)
    {
        const int i0 = (int) ((double) x / w * (double) data.size());
        const int i1 = jmax (i0 + 1, (int) ((double) (x + 1) / w * (double) data.size()));
        float lo = 0.0f, hi = 0.0f;
        for (int i = i0; i < i1 && i < (int) data.size(); ++i) { lo = jmin (lo, data[(size_t) i]); hi = jmax (hi, data[(size_t) i]); }
        top[(size_t) x] = mid - hi * scale * area.getHeight() * 0.5f;
        bot[(size_t) x] = mid - lo * scale * area.getHeight() * 0.5f;
    }
    fill.startNewSubPath (area.getX(), top[0]);
    for (int x = 1; x < w; ++x) fill.lineTo (area.getX() + (float) x, top[(size_t) x]);
    for (int x = w - 1; x >= 0; --x) fill.lineTo (area.getX() + (float) x, bot[(size_t) x]);
    fill.closeSubPath();

    g.setColour (VirusColours::accentGlow.withAlpha (0.25f));
    g.fillPath (fill);
    g.setColour (VirusColours::accent);
    g.strokePath (fill, PathStrokeType (1.0f));
}

//==============================================================================
// ScopeDisplay
//==============================================================================
void ScopeDisplay::setData (std::shared_ptr<const PreviewData> p, int m)
{
    preview = std::move (p);
    monitor = m;
    repaint();
}

void ScopeDisplay::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    drawDisplayBackground (g, b, 8, 4);
    auto area = b.reduced (3.0f, 6.0f);
    const float mid = area.getCentreY();
    g.setColour (Colours::white.withAlpha (0.12f));
    g.drawHorizontalLine ((int) mid, area.getX(), area.getRight());

    if (preview == nullptr || preview->full.empty())
    {
        g.setFont (CustomLookAndFeel::uiFont (11.0f));
        g.setColour (VirusColours::dimText);
        g.drawText ("rendering...", area, Justification::centred);
        return;
    }

    auto drawWave = [&] (const std::vector<float>& d, Colour c, bool filled)
    {
        if (d.empty()) return;
        const int w = jmax (1, (int) area.getWidth());
        Path p;
        std::vector<float> top ((size_t) w), bot ((size_t) w);
        for (int x = 0; x < w; ++x)
        {
            const int i0 = (int) ((double) x / w * (double) d.size());
            const int i1 = jmax (i0 + 1, (int) ((double) (x + 1) / w * (double) d.size()));
            float lo = 0.0f, hi = 0.0f;
            for (int i = i0; i < i1 && i < (int) d.size(); ++i) { lo = jmin (lo, d[(size_t) i]); hi = jmax (hi, d[(size_t) i]); }
            top[(size_t) x] = mid - jlimit (-1.0f, 1.0f, hi) * area.getHeight() * 0.5f;
            bot[(size_t) x] = mid - jlimit (-1.0f, 1.0f, lo) * area.getHeight() * 0.5f;
        }
        p.startNewSubPath (area.getX(), top[0]);
        for (int x = 1; x < w; ++x) p.lineTo (area.getX() + (float) x, top[(size_t) x]);
        for (int x = w - 1; x >= 0; --x) p.lineTo (area.getX() + (float) x, bot[(size_t) x]);
        p.closeSubPath();
        if (filled)
        {
            g.setColour (c.withAlpha (0.3f));
            g.fillPath (p);
        }
        g.setColour (c);
        g.strokePath (p, PathStrokeType (1.0f));
    };

    const bool showPunch = monitor == 0 || monitor == 1;
    const bool showRumble = monitor != 1;
    if (showRumble) drawWave (monitor >= 3 ? preview->chains[(size_t) (monitor - 3)] : preview->rumble, VirusColours::accent, true);
    if (showPunch)  drawWave (preview->punch, VirusColours::lightGrey.withAlpha (0.85f), false);

    // clip / ceiling indicator and the beat length
    g.setFont (CustomLookAndFeel::uiFont (10.0f, true));
    g.setColour (VirusColours::labelText);
    const double ms = preview->beatSamples * 1000.0 / preview->sampleRate;
    g.drawText (String (roundToInt (ms)) + " ms", area.reduced (4.0f, 0.0f), Justification::bottomRight);
    g.setColour (preview->peakFull > 0.99f ? VirusColours::accent : VirusColours::labelText);
    g.drawText ("peak " + String (Decibels::gainToDecibels (preview->peakFull), 1) + " dB", area.reduced (4.0f, 0.0f), Justification::topRight);

    // legend
    auto legend = area.reduced (4.0f, 2.0f).removeFromTop (12.0f);
    g.setColour (VirusColours::lightGrey);
    g.drawText ("PUNCH", legend.removeFromLeft (46.0f), Justification::centredLeft);
    g.setColour (VirusColours::accent);
    g.drawText ("RUMBLE", legend.removeFromLeft (56.0f), Justification::centredLeft);
}

//==============================================================================
// SpectrumDisplay
//==============================================================================
float SpectrumDisplay::xForFreq (double hz, Rectangle<float> a) const
{
    return a.getX() + a.getWidth() * (float) (std::log (jmax (20.0, hz) / 20.0) / std::log (topHz / 20.0));
}

float SpectrumDisplay::yForDb (double db, Rectangle<float> a) const
{
    return a.getY() + a.getHeight() * (1.0f - (float) ((db - lowDb) / (highDb - lowDb)));
}

void SpectrumDisplay::pushLive (const float* samples, int n, double sampleRate)
{
    liveRate = sampleRate;
    for (int i = 0; i < n; ++i)
    {
        liveRing[(size_t) livePos] = samples[i];
        livePos = (livePos + 1) % (int) liveRing.size();
    }
    if (n <= 0) return;
    lastLive = Time::getMillisecondCounter();

    constexpr int order = 12, size = 1 << order;
    static thread_local dsp::FFT fft (order);
    std::vector<float> buf ((size_t) size * 2, 0.0f);
    for (int i = 0; i < size; ++i)
        buf[(size_t) i] = liveRing[(size_t) ((livePos + i) % size)] * (float) (0.5 - 0.5 * std::cos (2.0 * MathConstants<double>::pi * i / (size - 1)));
    fft.performFrequencyOnlyForwardTransform (buf.data(), true);

    liveDb.resize (PreviewData::kSpectrumPoints);
    const double binHz = sampleRate / size;
    for (int i = 0; i < PreviewData::kSpectrumPoints; ++i)
    {
        const double f = PreviewData::spectrumFreq (i);
        const int bin = jlimit (1, size / 2 - 1, (int) std::round (f / binHz));
        const float db = Decibels::gainToDecibels (buf[(size_t) bin] * 4.0f / size, -120.0f);
        liveDb[(size_t) i] = liveDb[(size_t) i] < db ? db : liveDb[(size_t) i] * 0.85f + db * 0.15f;
    }
}

void SpectrumDisplay::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    CustomLookAndFeel::drawInsetBox (g, b, 3.0f);
    auto a = b.reduced (2.0f);

    // grid: decades and dB lines
    g.setFont (CustomLookAndFeel::uiFont (9.0f));
    for (double f : { 30.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
    {
        if (f > topHz) break;
        const float x = xForFreq (f, a);
        g.setColour (Colours::white.withAlpha (0.05f));
        g.drawVerticalLine ((int) x, a.getY(), a.getBottom());
        g.setColour (VirusColours::dimText);
        g.drawText (f >= 1000.0 ? String ((int) (f / 1000)) + "k" : String ((int) f), Rectangle<float> (x + 2.0f, a.getBottom() - 12.0f, 30.0f, 11.0f), Justification::centredLeft);
    }
    for (float db = highDb - 12.0f; db > lowDb; db -= 12.0f)
    {
        g.setColour (Colours::white.withAlpha (0.04f));
        g.drawHorizontalLine ((int) yForDb (db, a), a.getX(), a.getRight());
    }

    auto curvePath = [&] (const std::vector<float>& db)
    {
        Path p;
        for (int i = 0; i < (int) db.size(); ++i)
        {
            const double f = PreviewData::spectrumFreq (i);
            if (f > topHz) break;
            const float x = xForFreq (f, a), y = jlimit (a.getY(), a.getBottom(), yForDb (db[(size_t) i], a));
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        return p;
    };

    if (! spectrum.empty())
    {
        auto p = curvePath (spectrum);
        auto fill = p;
        fill.lineTo (p.getCurrentPosition().x, a.getBottom());
        fill.lineTo (a.getX(), a.getBottom());
        fill.closeSubPath();
        g.setGradientFill (ColourGradient (VirusColours::accentGlow.withAlpha (0.35f), 0.0f, a.getY(),
                                           VirusColours::accentGlow.withAlpha (0.04f), 0.0f, a.getBottom(), false));
        g.fillPath (fill);
        g.setColour (VirusColours::accent.withAlpha (0.8f));
        g.strokePath (p, PathStrokeType (1.2f));
    }

    if (! liveDb.empty() && Time::getMillisecondCounter() - lastLive < 400)
    {
        g.setColour (Colours::white.withAlpha (0.45f));
        g.strokePath (curvePath (liveDb), PathStrokeType (1.0f));
    }

    if (drawOverlay)
        drawOverlay (g, a);
}

//==============================================================================
// EnvelopeEditor
//==============================================================================
EnvelopeEditor::EnvelopeEditor (RumbleProcessor& p) : processor (p)
{
    setTooltip ("Volume shaping: drag the points. Bottom-left point = attack (left/right) and depth (up/down), "
                "middle point = hold, right point = release, the release line = curve. Double-click resets.");
}

RangedAudioParameter* EnvelopeEditor::param (const char* part) const
{
    return processor.apvts.getParameter (rp::envId (processor.envelopeBand, part));
}

rumble::EnvParams EnvelopeEditor::current() const
{
    rumble::EnvParams e;
    auto v = [this] (const char* part) { auto* p = param (part); return p != nullptr ? p->convertFrom0to1 (p->getValue()) : 0.0f; };
    e.depth = v ("Depth");
    e.attackMs = v ("Attack");
    e.holdMs = v ("Hold");
    e.releaseMs = v ("Release");
    e.curve = v ("Curve");
    return e;
}

double EnvelopeEditor::viewMs() const
{
    const auto e = current();
    double beatMs = 60000.0 / jlimit (40.0, 300.0, processor.getHostBpm()) * processor.hitRateBeats();
    if (preview != nullptr && preview->beatSamples > 0)
        beatMs = preview->beatSamples * 1000.0 / preview->sampleRate;
    return jmax (beatMs, (double) (jmax (0.5f, e.attackMs) + e.holdMs + e.releaseMs) * 1.1);
}

Rectangle<float> EnvelopeEditor::plotArea() const
{
    return getLocalBounds().toFloat().reduced (10.0f, 14.0f);
}

Point<float> EnvelopeEditor::handlePos (int h) const
{
    const auto e = current();
    const auto a = plotArea();
    const double ms = viewMs();
    auto x = [&] (double t) { return a.getX() + a.getWidth() * (float) (t / ms); };
    const float floorY = a.getY() + a.getHeight() * (e.depth * 0.01f);
    const double at = jmax (0.5f, e.attackMs);
    switch (h)
    {
        case Floor:   return { x (at), floorY };
        case Hold:    return { x (at + e.holdMs), floorY };
        case Release: return { x (at + e.holdMs + jmax (0.5f, e.releaseMs)), a.getY() };
        case Curve:
        default:
        {
            const double t = at + e.holdMs + jmax (0.5f, e.releaseMs) * 0.5;
            const float gain = rumble::envelopeGainAt (e, t);
            return { x (t), a.getBottom() - a.getHeight() * gain };
        }
    }
}

int EnvelopeEditor::handleAt (Point<float> p) const
{
    for (int h : { Release, Hold, Floor, Curve })
        if (handlePos (h).getDistanceFrom (p) < 9.0f)
            return h;
    return None;
}

void EnvelopeEditor::setParam (const char* part, float value)
{
    if (auto* p = param (part))
        p->setValueNotifyingHost (p->convertTo0to1 (std::round (value)));
}

void EnvelopeEditor::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    drawDisplayBackground (g, b, 8, 4);
    const auto a = plotArea();
    const auto e = current();
    const double ms = viewMs();

    // the rumble under the envelope (faint)
    if (preview != nullptr && ! preview->rumble.empty())
    {
        const auto& d = preview->rumble;
        const double dataMs = preview->beatSamples * 1000.0 / preview->sampleRate;
        float pk = 0.0f;
        for (float v : d) pk = jmax (pk, std::abs (v));
        const float scale = 1.0f / jmax (0.05f, pk);
        g.setColour (VirusColours::accent.withAlpha (0.16f));
        const int w = (int) a.getWidth();
        for (int x = 0; x < w; ++x)
        {
            const double t0 = ms * x / w, t1 = ms * (x + 1) / w;
            if (t0 > dataMs) break;
            const int i0 = (int) (t0 / dataMs * (double) d.size()), i1 = jmin ((int) d.size(), jmax (i0 + 1, (int) (t1 / dataMs * (double) d.size())));
            float m = 0.0f;
            for (int i = i0; i < i1; ++i) m = jmax (m, std::abs (d[(size_t) i]));
            const float hgt = m * scale * a.getHeight();
            g.drawVerticalLine ((int) a.getX() + x, a.getBottom() - hgt, a.getBottom());
        }
    }

    // the envelope
    Path p;
    const int steps = (int) a.getWidth();
    for (int i = 0; i <= steps; ++i)
    {
        const double t = ms * i / steps;
        const float gain = rumble::envelopeGainAt (e, t);
        const float x = a.getX() + a.getWidth() * (float) i / (float) steps, y = a.getBottom() - a.getHeight() * gain;
        if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
    }
    Path fill (p);
    fill.lineTo (a.getRight(), a.getBottom());
    fill.lineTo (a.getX(), a.getBottom());
    fill.closeSubPath();
    g.setColour (VirusColours::accent.withAlpha (0.08f));
    g.fillPath (fill);
    g.setColour (VirusColours::accentGlow.withAlpha (0.35f));
    g.strokePath (p, PathStrokeType (4.0f));
    g.setColour (VirusColours::accent);
    g.strokePath (p, PathStrokeType (1.8f));

    // handles
    for (int h : { Floor, Hold, Release, Curve })
    {
        const auto pos = handlePos (h);
        const float r = h == Curve ? 4.0f : 5.5f;
        const bool lit = h == hover || h == dragging;
        g.setColour (Colours::black.withAlpha (0.6f));
        g.fillEllipse (Rectangle<float> (r * 2 + 2, r * 2 + 2).withCentre (pos.translated (0.0f, 1.0f)));
        g.setColour (lit ? Colours::white : (h == Curve ? VirusColours::accentLight : VirusColours::accent));
        g.fillEllipse (Rectangle<float> (r * 2, r * 2).withCentre (pos));
    }

    // readout
    g.setFont (CustomLookAndFeel::uiFont (10.0f, true));
    g.setColour (VirusColours::labelText);
    const String band = rp::envNames()[processor.envelopeBand];
    g.drawText (band.toUpperCase() + "   depth " + String (roundToInt (e.depth)) + " %   attack " + String (roundToInt (e.attackMs))
                    + " ms   hold " + String (roundToInt (e.holdMs)) + " ms   release " + String (roundToInt (e.releaseMs)) + " ms",
                b.reduced (8.0f, 1.0f), Justification::topLeft);
    g.drawText (String (roundToInt (ms)) + " ms", b.reduced (8.0f, 1.0f), Justification::bottomRight);
}

void EnvelopeEditor::mouseMove (const MouseEvent& ev)
{
    const int h = handleAt (ev.position);
    if (h != hover)
    {
        hover = h;
        setMouseCursor (h == None ? MouseCursor::NormalCursor : h == Curve ? MouseCursor::UpDownResizeCursor : MouseCursor::DraggingHandCursor);
        repaint();
    }
}

void EnvelopeEditor::mouseDown (const MouseEvent& ev)
{
    dragging = handleAt (ev.position);
    dragStart = current();
    dragOrigin = ev.position;
    if (dragging == None) return;
    for (auto* part : rp::kEnvParts)
        if (auto* p = param (part)) p->beginChangeGesture();
}

void EnvelopeEditor::mouseDrag (const MouseEvent& ev)
{
    if (dragging == None) return;
    const auto a = plotArea();
    const double msPerPx = viewMs() / a.getWidth();
    const float dx = ev.position.x - dragOrigin.x, dy = ev.position.y - dragOrigin.y;
    switch (dragging)
    {
        case Floor:
            setParam ("Attack", (float) jlimit (0.0, 200.0, dragStart.attackMs + dx * msPerPx));
            setParam ("Depth", jlimit (0.0f, 100.0f, dragStart.depth + dy / a.getHeight() * 100.0f));
            break;
        case Hold:
            setParam ("Hold", (float) jlimit (0.0, 500.0, dragStart.holdMs + dx * msPerPx));
            break;
        case Release:
            setParam ("Release", (float) jlimit (1.0, 1000.0, dragStart.releaseMs + dx * msPerPx));
            break;
        case Curve:
            setParam ("Curve", jlimit (-100.0f, 100.0f, dragStart.curve + dy * 1.5f));
            break;
        default: break;
    }
    repaint();
}

void EnvelopeEditor::mouseUp (const MouseEvent&)
{
    if (dragging != None)
        for (auto* part : rp::kEnvParts)
            if (auto* p = param (part)) p->endChangeGesture();
    dragging = None;
    repaint();
}

void EnvelopeEditor::mouseDoubleClick (const MouseEvent& ev)
{
    const int h = handleAt (ev.position);
    auto reset = [this] (const char* part)
    {
        if (auto* p = param (part))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getDefaultValue());
            p->endChangeGesture();
        }
    };
    if (h == Floor)        { reset ("Attack"); reset ("Depth"); }
    else if (h == Hold)    reset ("Hold");
    else if (h == Release) reset ("Release");
    else if (h == Curve)   reset ("Curve");
    else for (auto* part : rp::kEnvParts) reset (part);
    repaint();
}

//==============================================================================
// CurveEditor
//==============================================================================
CurveEditor::CurveEditor (RumbleProcessor& p) : processor (p)
{
    setTooltip ("Clip curve: input (left to right, up to twice the ceiling) against output. "
                "Draw on it to switch to Curve mode and shape your own clipper. Double-click resets it.");
}

void CurveEditor::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    drawDisplayBackground (g, b, 4, 4);
    const auto a = plotArea();

    // ceiling line and the linear reference
    g.setColour (Colours::white.withAlpha (0.12f));
    g.drawLine (a.getX(), a.getBottom(), a.getCentreX(), a.getY(), 1.0f);
    g.setColour (VirusColours::accent.withAlpha (0.25f));
    g.drawHorizontalLine ((int) a.getY(), a.getX(), a.getRight());

    const int mode = (int) processor.apvts.getRawParameterValue (rp::ID::clipMode)->load();
    const auto& curve = processor.getClipCurve();
    Path p;
    const int steps = (int) a.getWidth();
    for (int i = 0; i <= steps; ++i)
    {
        const float u = 2.0f * (float) i / (float) steps;
        const float v = rumble::clipSample ((rumble::ClipMode) mode, u, 1.0f, curve);
        const float x = a.getX() + a.getWidth() * (float) i / (float) steps, y = a.getBottom() - a.getHeight() * v;
        if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
    }
    g.setColour (VirusColours::accentGlow.withAlpha (0.3f));
    g.strokePath (p, PathStrokeType (4.0f));
    g.setColour (mode == 2 ? VirusColours::accent : VirusColours::accentLight.withAlpha (0.7f));
    g.strokePath (p, PathStrokeType (1.6f));

    g.setFont (CustomLookAndFeel::uiFont (9.5f, true));
    g.setColour (VirusColours::labelText);
    g.drawText (rp::clipModeNames()[jlimit (0, 2, mode)].toUpperCase(), b.reduced (6.0f, 3.0f), Justification::bottomRight);
}

void CurveEditor::drawAt (Point<float> pos, bool connect)
{
    const auto a = plotArea();
    const int idx = jlimit (0, rumble::kCurvePoints - 1, roundToInt ((pos.x - a.getX()) / a.getWidth() * (rumble::kCurvePoints - 1)));
    const float val = jlimit (0.0f, 1.0f, (a.getBottom() - pos.y) / a.getHeight());
    auto c = processor.getClipCurve();
    if (connect && lastIndex >= 0 && lastIndex != idx)
    {
        const int step = idx > lastIndex ? 1 : -1;
        for (int i = lastIndex; i != idx; i += step)
            c[(size_t) i] = lastValue + (val - lastValue) * (float) (i - lastIndex) / (float) (idx - lastIndex);
    }
    c[(size_t) idx] = val;
    c[0] = 0.0f;
    // keep it monotonic so the clipper never folds back
    for (int i = 1; i < rumble::kCurvePoints; ++i)
        c[(size_t) i] = jmax (c[(size_t) i], c[(size_t) i - 1]);
    processor.setClipCurve (c);
    lastIndex = idx;
    lastValue = val;
    repaint();
}

void CurveEditor::mouseDown (const MouseEvent& e)
{
    if (auto* p = processor.apvts.getParameter (rp::ID::clipMode))
        if (p->convertFrom0to1 (p->getValue()) != 2.0f)
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (2.0f));
            p->endChangeGesture();
        }
    lastIndex = -1;
    drawAt (e.position, false);
}

void CurveEditor::mouseDrag (const MouseEvent& e)  { drawAt (e.position, true); }

void CurveEditor::mouseDoubleClick (const MouseEvent&)
{
    processor.setClipCurve (rumble::defaultClipCurve());
    repaint();
}
