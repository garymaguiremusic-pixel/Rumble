#pragma once

#include "Widgets.h"

//==============================================================================
/** Dark display window with a faint grid (shared look of every display). */
void drawDisplayBackground (juce::Graphics&, juce::Rectangle<float>, int vLines = 8, int hLines = 4);

//==============================================================================
/** One hit's waveform (the chain cards). */
class WaveDisplay : public juce::Component,
                    public juce::SettableTooltipClient
{
public:
    void setData (const std::vector<float>& samples);
    void setMessage (const juce::String& m)   { message = m; repaint(); }
    void paint (juce::Graphics&) override;

    std::function<void()> onClick;
    void mouseUp (const juce::MouseEvent& e) override { if (onClick && e.mouseWasClicked()) onClick(); }

private:
    std::vector<float> mins, maxs;
    std::vector<float> data;
    juce::String message;
};

//==============================================================================
/** The full kick over one beat: punch and rumble drawn on top of each other. */
class ScopeDisplay : public juce::Component,
                     public juce::SettableTooltipClient
{
public:
    void setData (std::shared_ptr<const PreviewData>, int monitor);
    void paint (juce::Graphics&) override;

private:
    std::shared_ptr<const PreviewData> preview;
    int monitor = 0;
};

//==============================================================================
/** Log-frequency spectrum with an overlay callback (curves, crossover markers) and an
    optional live analyser line. */
class SpectrumDisplay : public juce::Component,
                        public juce::SettableTooltipClient
{
public:
    SpectrumDisplay (float minDb = -90.0f, float maxDb = 6.0f, float maxHz = 16000.0f) : lowDb (minDb), highDb (maxDb), topHz (maxHz) {}

    void setSpectrum (const std::vector<float>& db)   { spectrum = db; repaint(); }
    void pushLive (const float* samples, int n, double sampleRate);
    void paint (juce::Graphics&) override;

    float xForFreq (double hz, juce::Rectangle<float> area) const;
    float yForDb (double db, juce::Rectangle<float> area) const;

    std::function<void (juce::Graphics&, juce::Rectangle<float>)> drawOverlay;

private:
    float lowDb, highDb, topHz;
    std::vector<float> spectrum;
    std::vector<float> liveRing = std::vector<float> (4096, 0.0f);
    int livePos = 0;
    std::vector<float> liveDb;
    double liveRate = 48000.0;
    juce::uint32 lastLive = 0;
};

//==============================================================================
/** The ducking envelope (volume shaping) over one beat, with draggable points:
      - the floor point: attack time (x) and depth (y)
      - the hold point: hold time
      - the release point: release time
      - the middle of the release: the curve (drag up / down) */
class EnvelopeEditor : public juce::Component,
                       public juce::SettableTooltipClient
{
public:
    explicit EnvelopeEditor (RumbleProcessor&);

    void setPreview (std::shared_ptr<const PreviewData> p) { preview = std::move (p); repaint(); }
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    enum Handle { None = -1, Floor = 0, Hold, Release, Curve };
    rumble::EnvParams current() const;
    double viewMs() const;
    juce::Rectangle<float> plotArea() const;
    juce::Point<float> handlePos (int h) const;
    int handleAt (juce::Point<float>) const;
    void setParam (const char* part, float value);
    juce::RangedAudioParameter* param (const char* part) const;

    RumbleProcessor& processor;
    std::shared_ptr<const PreviewData> preview;
    int hover = None, dragging = None;
    rumble::EnvParams dragStart;
    juce::Point<float> dragOrigin;
};

//==============================================================================
/** The clipper's transfer curve. In Curve mode it can be drawn with the mouse
    (double-click resets it); in Hard / Soft mode it shows that shape. */
class CurveEditor : public juce::Component,
                    public juce::SettableTooltipClient
{
public:
    explicit CurveEditor (RumbleProcessor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    void drawAt (juce::Point<float>, bool connect);
    juce::Rectangle<float> plotArea() const { return getLocalBounds().toFloat().reduced (4.0f); }

    RumbleProcessor& processor;
    int lastIndex = -1;
    float lastValue = 0.0f;
};
