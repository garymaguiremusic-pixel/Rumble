#include "PluginProcessor.h"

#ifndef RUMBLE_HEADLESS
 #include "PluginEditor.h"
#endif

using namespace juce;
using namespace rumble;
using rpreset::Level;

//==============================================================================
/** Renders the display previews in the background. A newer request cancels the one running. */
class RumbleProcessor::PreviewThread : public Thread
{
public:
    explicit PreviewThread (RumbleProcessor& p) : Thread ("TechnoRumble previews"), owner (p) { startThread (Priority::low); }
    ~PreviewThread() override { stopThread (4000); }

    void request (RenderSettings rs, double beats)
    {
        {
            const ScopedLock sl (lock);
            pending = std::move (rs);
            pendingBeats = beats;
            hasPending = true;
        }
        notify();
    }

    std::shared_ptr<const PreviewData> get() const
    {
        const ScopedLock sl (lock);
        return result;
    }

private:
    bool newRequestWaiting() const
    {
        const ScopedLock sl (lock);
        return hasPending || threadShouldExit();
    }

    static std::vector<float> lastBeatMono (const RenderResult& r, int beat)
    {
        std::vector<float> out ((size_t) beat, 0.0f);
        const int start = r.length() - beat;
        for (int i = 0; i < beat && start + i < r.length(); ++i)
            if (start + i >= 0)
                out[(size_t) i] = 0.5f * (r.left[(size_t) (start + i)] + r.right[(size_t) (start + i)]);
        return out;
    }

    static std::vector<float> spectrum (const std::vector<float>& x, double sampleRate)
    {
        constexpr int order = 13, size = 1 << order;
        dsp::FFT fft (order);
        std::vector<float> buf ((size_t) size * 2, 0.0f);
        const int n = std::min ((int) x.size(), size);
        for (int i = 0; i < n; ++i)
            buf[(size_t) i] = x[(size_t) i] * (float) (0.5 - 0.5 * std::cos (2.0 * MathConstants<double>::pi * i / (n - 1)));
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);

        std::vector<float> out (PreviewData::kSpectrumPoints, -120.0f);
        const double binHz = sampleRate / size;
        const double norm = 4.0 / std::max (1, n);
        for (int i = 0; i < PreviewData::kSpectrumPoints; ++i)
        {
            const double f = PreviewData::spectrumFreq (i);
            const double f0 = f / std::pow (2.0, 1.0 / 24.0), f1 = f * std::pow (2.0, 1.0 / 24.0);
            const int b0 = jlimit (1, size / 2 - 1, (int) std::floor (f0 / binHz));
            const int b1 = jlimit (b0, size / 2 - 1, (int) std::ceil (f1 / binHz));
            float mag = 0.0f;
            for (int b = b0; b <= b1; ++b) mag = jmax (mag, buf[(size_t) b]);
            out[(size_t) i] = Decibels::gainToDecibels ((float) (mag * norm), -120.0f);
        }
        return out;
    }

    void run() override
    {
        while (! threadShouldExit())
        {
            wait (-1);
            for (;;)
            {
                RenderSettings rs;
                double beats = 1.0;
                {
                    const ScopedLock sl (lock);
                    if (! hasPending) break;
                    rs = pending;
                    beats = pendingBeats;
                    hasPending = false;
                }

                auto data = std::make_shared<PreviewData>();
                data->sampleRate = rs.sampleRate;
                const int beat = (int) std::lround (beats * 60.0 / rs.bpm * rs.sampleRate);
                data->beatSamples = beat;
                const int total = beat * 3;

                auto render = [&] (Monitor m, int onlyChain) -> std::optional<RenderResult>
                {
                    if (newRequestWaiting()) return std::nullopt;
                    RenderSettings r = rs;
                    r.params.monitor = m;
                    if (onlyChain >= 0)
                        for (int c = 0; c < kNumChains; ++c)
                            if (c != onlyChain) r.chains[(size_t) c].active = false;
                    if (m == Monitor::Punch)
                        for (auto& c : r.chains) c.active = false;
                    return offline::renderHits (r, 3, beats, total);
                };

                auto full = render (Monitor::Full, -1);
                if (! full) continue;
                data->full = lastBeatMono (*full, beat);
                for (float v : data->full) data->peakFull = std::max (data->peakFull, std::abs (v));
                data->spectrumFull = spectrum (data->full, rs.sampleRate);

                auto punch = render (Monitor::Punch, -1);
                if (! punch) continue;
                data->punch = lastBeatMono (*punch, beat);

                auto rum = render (Monitor::Rumble, -1);
                if (! rum) continue;
                data->rumble = lastBeatMono (*rum, beat);
                data->spectrumRumble = spectrum (data->rumble, rs.sampleRate);

                bool cancelled = false;
                for (int c = 0; c < kNumChains; ++c)
                {
                    if (! rs.chains[(size_t) c].active) continue;
                    auto one = render ((Monitor) ((int) Monitor::Rumble1 + c), c);
                    if (! one) { cancelled = true; break; }
                    data->chains[(size_t) c] = lastBeatMono (*one, beat);
                }
                if (cancelled) continue;

                {
                    const ScopedLock sl (lock);
                    result = data;
                }
                ++owner.previewVersion;
            }
        }
    }

    RumbleProcessor& owner;
    CriticalSection lock;
    RenderSettings pending;
    double pendingBeats = 1.0;
    bool hasPending = false;
    std::shared_ptr<const PreviewData> result;
};

//==============================================================================
RumbleProcessor::RumbleProcessor()
    : AudioProcessor (BusesProperties()
                          .withOutput ("Output", AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "TechnoRumble", rp::createLayout())
{
    cache.init (apvts);
    formats.registerBasicFormats();

    chains[0] = ChainSpec::init();
    postAllChains();

    // the start-up state is the Init preset of every level
    for (auto l : { Level::Global, Level::Chains, Level::Blend })
    {
        loadedNames[levelKey (l, 0)] = "Init";
        loadedHashes[levelKey (l, 0)] = rstate::hashVar (captureLevel (l, 0));
    }
    for (int c = 0; c < kNumChains; ++c)
        loadedHashes[levelKey (Level::Chain, c)] = rstate::hashVar (captureLevel (Level::Chain, c));

    previewThread = std::make_unique<PreviewThread> (*this);
    lastSnapshot = undoSnapshot();
    lastSnapshotText = JSON::toString (lastSnapshot, true);
    setLatencySamples (Oversampler4x::kLatency);
    startTimerHz (20);
}

RumbleProcessor::~RumbleProcessor()
{
    stopTimer();
    cancelPendingUpdate();
    previewThread.reset();
}

//==============================================================================
bool RumbleProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != AudioChannelSet::stereo() && out != AudioChannelSet::mono())
        return false;
    if (layouts.inputBuses.size() > 0)
    {
        const auto in = layouts.getChannelSet (true, 0);
        if (! in.isDisabled() && in != AudioChannelSet::stereo() && in != AudioChannelSet::mono())
            return false;
    }
    return true;
}

void RumbleProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentRate = sampleRate;
    monoScratch.assign ((size_t) jmax (1, samplesPerBlock), 0.0f);
    engine.prepare (sampleRate, samplesPerBlock);
    postAllChains();   // chains are built for the sample rate
    if (punchSample != nullptr)
    {
        auto copy = std::make_unique<SampleData> (*punchSample);
        engine.postSample (std::move (copy));
    }
    engine.setParams (cache.read());
    engine.setClipCurve (clipCurve);
    engine.reset();
    pendingLatency = engine.getLatency();
    setLatencySamples (pendingLatency.load());
    reportedLatency = pendingLatency.load();
    analyserFifo.reset();
}

void RumbleProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();

    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm())
                hostBpm.store (*bpm);

    engine.setTempo (hostBpm.load());
    engine.setParams (cache.read());
    engine.setClipCurve (clipCurve);

    for (const auto meta : midi)
    {
        const auto msg = meta.getMessage();
        if (msg.isNoteOn())
            engine.addHit (meta.samplePosition, msg.getFloatVelocity());
    }
    if (previewHitRequested.exchange (false))
        engine.addHit (0, 1.0f);

    // sidechain input (an enabled input bus)
    const float* inL = nullptr;
    const float* inR = nullptr;
    if (getBusCount (true) > 0 && getBus (true, 0)->isEnabled())
    {
        auto in = getBusBuffer (buffer, true, 0);
        if (in.getNumChannels() > 0)
        {
            inL = in.getReadPointer (0);
            inR = in.getNumChannels() > 1 ? in.getReadPointer (1) : inL;
        }
    }

    auto out = getBusBuffer (buffer, false, 0);
    const int outCh = out.getNumChannels();
    float* outL = outCh > 0 ? out.getWritePointer (0) : nullptr;
    float* outR = outCh > 1 ? out.getWritePointer (1) : nullptr;

    // the engine processes in sub-blocks, reading each input segment before writing that
    // segment's output, so input and output may share memory
    if (outL != nullptr)
    {
        if (outR == nullptr)
        {
            if ((int) monoScratch.size() < n) monoScratch.resize ((size_t) n);   // only if the host exceeds the prepared block size
            outR = monoScratch.data();
        }
        engine.process (inL, inR, outL, outR, n);
        if (outCh == 1)
            for (int i = 0; i < n; ++i) outL[i] = 0.5f * (outL[i] + outR[i]);

        // analyser + meter
        float pk = outputPeak.load();
        int s1, z1, s2, z2;
        analyserFifo.prepareToWrite (n, s1, z1, s2, z2);
        for (int i = 0; i < z1; ++i) analyserBuffer[(size_t) (s1 + i)] = 0.5f * (outL[i] + (outCh > 1 ? outR[i] : outL[i]));
        for (int i = 0; i < z2; ++i) analyserBuffer[(size_t) (s2 + i)] = 0.5f * (outL[z1 + i] + (outCh > 1 ? outR[z1 + i] : outL[z1 + i]));
        analyserFifo.finishedWrite (z1 + z2);
        for (int i = 0; i < n; ++i) pk = jmax (pk, std::abs (outL[i]));
        outputPeak.store (pk);
    }

    midi.clear();

    const int lat = engine.getLatency();
    if (lat != pendingLatency.load())
    {
        pendingLatency = lat;
        triggerAsyncUpdate();
    }
}

void RumbleProcessor::handleAsyncUpdate()
{
    const int lat = pendingLatency.load();
    if (lat != reportedLatency)
    {
        reportedLatency = lat;
        setLatencySamples (lat);
    }
}

bool RumbleProcessor::isSidechainConnected() const
{
    return getBusCount (true) > 0 && getBus (true, 0)->isEnabled();
}

int RumbleProcessor::readAnalyser (float* dest, int maxSamples)
{
    int s1, z1, s2, z2;
    analyserFifo.prepareToRead (jmin (maxSamples, analyserFifo.getNumReady()), s1, z1, s2, z2);
    std::copy (analyserBuffer.begin() + s1, analyserBuffer.begin() + s1 + z1, dest);
    std::copy (analyserBuffer.begin() + s2, analyserBuffer.begin() + s2 + z2, dest + z1);
    analyserFifo.finishedRead (z1 + z2);
    return z1 + z2;
}

void RumbleProcessor::previewHit()
{
    previewHitRequested = true;
}

//==============================================================================
// Chains
//==============================================================================
void RumbleProcessor::postAllChains()
{
    for (int i = 0; i < kNumChains; ++i)
        engine.postChain (i, chains[(size_t) i]);
}

void RumbleProcessor::chainsChanged()
{
    ++chainsVersion;
    sendChangeMessage();
}

int RumbleProcessor::numActiveChains() const
{
    int n = 0;
    for (auto& c : chains) n += c.active ? 1 : 0;
    return n;
}

void RumbleProcessor::setChain (int slot, ChainSpec spec, bool normalise)
{
    if (normalise && spec.active)
        offline::normaliseChain (spec, makeRenderSettings (32000.0));
    chains[(size_t) slot] = std::move (spec);
    engine.postChain (slot, chains[(size_t) slot]);
    chainsChanged();
}

void RumbleProcessor::setModuleValue (int slot, int module, int param, float value)
{
    auto& c = chains[(size_t) slot];
    if (module < 0 || module >= (int) c.modules.size()) return;
    const auto& info = moduleInfo (c.modules[(size_t) module].type).params[(size_t) param];
    value = jlimit ((float) info.min, (float) info.max, std::round (value));
    c.modules[(size_t) module].values[(size_t) param] = value;
    if (auto* dsp = engine.getLatestChain (slot); dsp != nullptr && module < dsp->numModules())
        dsp->module (module).values[(size_t) param].store (value);
    chainsChanged();
}

void RumbleProcessor::setModuleBypass (int slot, int module, bool bypassed)
{
    auto& c = chains[(size_t) slot];
    if (module < 0 || module >= (int) c.modules.size()) return;
    c.modules[(size_t) module].bypassed = bypassed;
    if (auto* dsp = engine.getLatestChain (slot); dsp != nullptr && module < dsp->numModules())
        dsp->module (module).bypassed.store (bypassed);
    chainsChanged();
}

void RumbleProcessor::addModule (int slot, ModuleType type, int insertAt)
{
    auto c = chains[(size_t) slot];
    if ((int) c.modules.size() >= kMaxModules) return;
    if (insertAt < 0 || insertAt > (int) c.modules.size()) insertAt = (int) c.modules.size();
    c.modules.insert (c.modules.begin() + insertAt, ModuleSpec::make (type));
    c.active = true;
    setChain (slot, std::move (c));
}

void RumbleProcessor::removeModule (int slot, int module)
{
    auto c = chains[(size_t) slot];
    if (module < 0 || module >= (int) c.modules.size()) return;
    c.modules.erase (c.modules.begin() + module);
    setChain (slot, std::move (c));
}

void RumbleProcessor::moveModule (int slot, int from, int to)
{
    auto c = chains[(size_t) slot];
    const int n = (int) c.modules.size();
    if (from < 0 || from >= n || to < 0 || to >= n || from == to) return;
    auto m = c.modules[(size_t) from];
    c.modules.erase (c.modules.begin() + from);
    c.modules.insert (c.modules.begin() + to, m);
    setChain (slot, std::move (c));
}

void RumbleProcessor::randomiseChain (int slot)
{
    const auto seed = (std::uint32_t) Random::getSystemRandom().nextInt (0x7fffffff) | 1u;
    setChain (slot, rumble::randomiseChain (seed), true);
    loadedNames[levelKey (Level::Chain, slot)] = String (chains[(size_t) slot].name);
    loadedHashes[levelKey (Level::Chain, slot)] = rstate::hashVar (captureLevel (Level::Chain, slot));
}

void RumbleProcessor::addChain (int slot)
{
    setChain (slot, ChainSpec::init());
    loadedNames[levelKey (Level::Chain, slot)] = "Init";
    loadedHashes[levelKey (Level::Chain, slot)] = rstate::hashVar (captureLevel (Level::Chain, slot));
}

void RumbleProcessor::removeChain (int slot)
{
    setChain (slot, ChainSpec());
}

void RumbleProcessor::copyChain (int slot)    { clipboard = chains[(size_t) slot]; }

void RumbleProcessor::pasteChain (int slot)
{
    if (clipboard)
        setChain (slot, *clipboard);
}

//==============================================================================
// Punch sample, clip curve, locks
//==============================================================================
bool RumbleProcessor::loadPunchSample (const File& file, String& error)
{
    std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
    {
        error = "Could not read " + file.getFileName();
        return false;
    }
    const int len = (int) std::min<int64> (reader->lengthInSamples, (int64) (reader->sampleRate * 4.0));
    if (len <= 0)
    {
        error = file.getFileName() + " is empty";
        return false;
    }
    AudioBuffer<float> buf ((int) jmax (1u, reader->numChannels), len);
    reader->read (&buf, 0, len, 0, true, true);

    auto s = std::make_unique<SampleData>();
    s->sampleRate = reader->sampleRate;
    s->name = file.getFileNameWithoutExtension().toStdString();
    s->left.assign (buf.getReadPointer (0), buf.getReadPointer (0) + len);
    if (buf.getNumChannels() > 1)
        s->right.assign (buf.getReadPointer (1), buf.getReadPointer (1) + len);

    punchSample = std::make_shared<SampleData> (*s);
    punchSampleFile = file;
    engine.postSample (std::move (s));
    if (auto* p = apvts.getParameter (rp::ID::punchSource))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) PunchSource::Sample));
    chainsChanged();
    return true;
}

void RumbleProcessor::clearPunchSample()
{
    punchSample.reset();
    punchSampleFile = File();
    engine.postSample (std::make_unique<SampleData>());
    chainsChanged();
}

String RumbleProcessor::getPunchSampleName() const
{
    return punchSample != nullptr ? String (punchSample->name) : String();
}

void RumbleProcessor::setClipCurve (const ClipCurve& c)
{
    clipCurve = c;
    chainsChanged();
}

void RumbleProcessor::setLocked (Lock l, bool on)
{
    locks[(size_t) l] = on;
    sendChangeMessage();
}

double RumbleProcessor::hitRateBeats() const
{
    static const double beats[] = { 0.5, 1.0, 2.0, 4.0 };
    return beats[jlimit (0, 3, hitRateIndex)];
}

RenderSettings RumbleProcessor::makeRenderSettings (double sampleRate) const
{
    RenderSettings rs;
    rs.params = cache.read();
    rs.chains = chains;
    rs.clipCurve = clipCurve;
    rs.sampleRate = sampleRate;
    rs.bpm = jlimit (40.0, 300.0, hostBpm.load());
    const auto src = rs.params.punch.source;
    rs.sample = src == PunchSource::Sidechain ? capturedKick : punchSample;
    if (src == PunchSource::Sidechain && capturedKick == nullptr)
        rs.params.punch.source = PunchSource::Synth;   // nothing captured yet: preview with the synth
    if (src == PunchSource::Sample && punchSample == nullptr)
        rs.params.punch.source = PunchSource::Synth;
    return rs;
}

//==============================================================================
// Previews (timer)
//==============================================================================
std::shared_ptr<const PreviewData> RumbleProcessor::getPreview() const
{
    return previewThread != nullptr ? previewThread->get() : nullptr;
}

void RumbleProcessor::requestPreview()
{
    previewDirty = true;
}

void RumbleProcessor::timerCallback()
{
    engine.collectGarbage();

    // sidechain capture
    {
        SampleData captured;
        if (engine.fetchCapturedKick (captured) && captured.length() > 0)
        {
            capturedKick = std::make_shared<SampleData> (std::move (captured));
            previewDirty = true;
        }
    }

    // anything changed since the last preview?
    const auto& params = getParameters();
    if (lastParamValues.size() != (size_t) params.size())
        lastParamValues.assign ((size_t) params.size(), -1.0f);
    for (int i = 0; i < params.size(); ++i)
    {
        auto* rp = dynamic_cast<RangedAudioParameter*> (params[i]);
        if (rp == nullptr || rp->getParameterID() == rp::ID::monitor) continue;
        const float v = params[i]->getValue();
        if (v != lastParamValues[(size_t) i])
        {
            lastParamValues[(size_t) i] = v;
            previewDirty = true;
        }
    }
    if (chainsVersion != lastChainsVersion || hostBpm.load() != lastPreviewBpm || hitRateIndex != lastHitRate)
    {
        lastChainsVersion = chainsVersion;
        lastPreviewBpm = hostBpm.load();
        lastHitRate = hitRateIndex;
        previewDirty = true;
    }
    if (previewDirty && previewThread != nullptr)
    {
        previewDirty = false;
        previewThread->request (makeRenderSettings (32000.0), hitRateBeats());
    }

    // undo snapshots, twice a second, never in the middle of a drag
    if (++undoCountdown >= 10)
    {
        undoCountdown = 0;
        if (! ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        {
            auto snap = undoSnapshot();
            auto text = JSON::toString (snap, true);
            if (text != lastSnapshotText)
            {
                undoStack.push_back (lastSnapshot);
                if (undoStack.size() > 64) undoStack.erase (undoStack.begin());
                redoStack.clear();
                lastSnapshot = snap;
                lastSnapshotText = text;
                sendChangeMessage();
            }
        }
    }
}

//==============================================================================
// Undo
//==============================================================================
var RumbleProcessor::undoSnapshot() const
{
    auto* o = new DynamicObject();
    o->setProperty ("params", captureParams ([] (const String& id) { return id != rp::ID::monitor; }));
    Array<var> cs;
    for (auto& c : chains) cs.add (rstate::chainToVar (c));
    o->setProperty ("chains", cs);
    o->setProperty ("clipCurve", rstate::curveToVar (clipCurve));
    return var (o);
}

void RumbleProcessor::restoreSnapshot (const var& snap)
{
    applyParams (snap.getProperty ("params", var()), [] (const String& id) { return id != rp::ID::monitor; });
    if (auto* cs = snap.getProperty ("chains", var()).getArray())
        for (int i = 0; i < jmin (kNumChains, cs->size()); ++i)
        {
            auto spec = rstate::chainFromVar ((*cs)[i]);
            if (spec != chains[(size_t) i])
            {
                chains[(size_t) i] = spec;
                engine.postChain (i, spec);
            }
        }
    clipCurve = rstate::curveFromVar (snap.getProperty ("clipCurve", var()));
    lastSnapshot = undoSnapshot();
    lastSnapshotText = JSON::toString (lastSnapshot, true);
    chainsChanged();
}

void RumbleProcessor::undo()
{
    if (undoStack.empty()) return;
    redoStack.push_back (lastSnapshot);
    auto s = undoStack.back();
    undoStack.pop_back();
    restoreSnapshot (s);
}

void RumbleProcessor::redo()
{
    if (redoStack.empty()) return;
    undoStack.push_back (lastSnapshot);
    auto s = redoStack.back();
    redoStack.pop_back();
    restoreSnapshot (s);
}

//==============================================================================
// Presets
//==============================================================================
var RumbleProcessor::captureParams (std::function<bool (const String&)> include) const
{
    auto* o = new DynamicObject();
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (p))
            if (include (rp->getParameterID()))
                o->setProperty (rp->getParameterID(), (double) rp->convertFrom0to1 (rp->getValue()));
    return var (o);
}

void RumbleProcessor::applyParams (const var& values, std::function<bool (const String&)> include)
{
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (p))
        {
            const auto id = rp->getParameterID();
            if (! include (id)) continue;
            const float v = values.hasProperty (id) ? (float) (double) values.getProperty (id, 0.0)
                                                    : rp->convertFrom0to1 (rp->getDefaultValue());
            const float norm = rp->convertTo0to1 (v);
            if (std::abs (norm - rp->getValue()) > 1.0e-6f)
            {
                rp->beginChangeGesture();
                rp->setValueNotifyingHost (norm);
                rp->endChangeGesture();
            }
        }
}

void RumbleProcessor::applyChainVar (int slot, const var& v)
{
    auto spec = rstate::chainFromVar (v);
    const bool autoTrim = (bool) v.getProperty ("autoTrim", false);
    setChain (slot, std::move (spec), autoTrim);
}

String RumbleProcessor::levelKey (Level l, int slot) const
{
    return rpreset::levelName (l) + (l == Level::Chain ? String (slot) : String());
}

var RumbleProcessor::captureLevel (Level level, int slot) const
{
    using rp::Group;
    auto* o = new DynamicObject();
    auto chainsArray = [this]
    {
        Array<var> a;
        for (auto& c : chains) a.add (rstate::chainToVar (c));
        return a;
    };

    switch (level)
    {
        case Level::Chain:
        {
            o->setProperty ("chain", rstate::chainToVar (chains[(size_t) slot]));
            auto* p = new DynamicObject();
            for (auto* part : { "Space", "Drive", "Tone", "Volume" })
                if (auto* a = cache.get (rp::chainId (slot, part)))
                    p->setProperty (String (part).toLowerCase(), (double) a->load());
            o->setProperty ("params", var (p));
            break;
        }
        case Level::Chains:
            o->setProperty ("chains", chainsArray());
            o->setProperty ("params", captureParams ([] (const String& id)
            {
                const auto g = rp::groupOf (id);
                return g == Group::Chain1 || g == Group::Chain2 || g == Group::Chain3 || g == Group::ChainsBus || g == Group::Processing;
            }));
            break;
        case Level::Blend:
            o->setProperty ("params", captureParams ([] (const String& id)
            {
                const auto g = rp::groupOf (id);
                return g == Group::Blend || g == Group::Punch;
            }));
            o->setProperty ("clipCurve", rstate::curveToVar (clipCurve));
            break;
        case Level::Global:
        default:
            o->setProperty ("chains", chainsArray());
            o->setProperty ("params", captureParams ([] (const String& id) { return rp::groupOf (id) != Group::Global; }));
            o->setProperty ("clipCurve", rstate::curveToVar (clipCurve));
            break;
    }
    return var (o);
}

void RumbleProcessor::applyLevel (Level level, const var& data, int slot)
{
    using rp::Group;
    const auto params = data.getProperty ("params", var());

    auto chainLocked = [this] (int c) { return isLocked (chainLock (c)); };
    auto chainGroup = [] (Group g) { return g == Group::Chain1 ? 0 : g == Group::Chain2 ? 1 : g == Group::Chain3 ? 2 : -1; };

    auto applyChains = [&] (bool respectBankLock)
    {
        if (respectBankLock && isLocked (Lock::Chains))
            return;
        if (auto* a = data.getProperty ("chains", var()).getArray())
            for (int c = 0; c < jmin (kNumChains, a->size()); ++c)
                if (! chainLocked (c))
                    applyChainVar (c, (*a)[c]);
        applyParams (params, [&] (const String& id)
        {
            const auto g = rp::groupOf (id);
            if (const int c = chainGroup (g); c >= 0) return ! chainLocked (c);
            if (g == Group::ChainsBus) return true;
            if (g == Group::Processing) return ! isLocked (Lock::Processing);
            return false;
        });
    };

    auto applyBlend = [&] (bool respectLock)
    {
        if (respectLock && isLocked (Lock::Blend))
            return;
        applyParams (params, [] (const String& id) { const auto g = rp::groupOf (id); return g == Group::Blend || g == Group::Punch; });
        if (data.hasProperty ("clipCurve"))
            clipCurve = rstate::curveFromVar (data.getProperty ("clipCurve", var()));
    };

    switch (level)
    {
        case Level::Chain:
        {
            applyChainVar (slot, data.getProperty ("chain", var()));
            for (auto* part : { "Space", "Drive", "Tone", "Volume" })
                if (auto* p = apvts.getParameter (rp::chainId (slot, part)))
                {
                    const auto key = String (part).toLowerCase();
                    const float v = params.hasProperty (key) ? (float) (double) params.getProperty (key, 0.0) : p->convertFrom0to1 (p->getDefaultValue());
                    p->setValueNotifyingHost (p->convertTo0to1 (v));
                }
            break;
        }
        case Level::Chains: applyChains (false); break;
        case Level::Blend:  applyBlend (false); break;
        case Level::Global:
        default:
            applyChains (true);
            applyBlend (true);
            break;
    }
    chainsChanged();
}

bool RumbleProcessor::loadPreset (const rpreset::Preset& p, int slot, String& error)
{
    var data;
    if (! presets.load (p, data, error))
        return false;
    if (p.level == Level::Chain && isLocked (chainLock (slot)))
    {
        error = "Rumble " + String (slot + 1) + " is locked.";
        return false;
    }
    applyLevel (p.level, data, slot);
    if (p.level == Level::Chain)
    {
        chains[(size_t) slot].name = p.name.toStdString();
        engine.postChain (slot, chains[(size_t) slot]);
    }
    loadedNames[levelKey (p.level, slot)] = p.name;
    loadedHashes[levelKey (p.level, slot)] = rstate::hashVar (captureLevel (p.level, slot));

    // a global preset also sets the names shown for the other levels
    if (p.level == Level::Global || p.level == Level::Chains)
        for (int c = 0; c < kNumChains; ++c)
        {
            loadedNames[levelKey (Level::Chain, c)] = String (chains[(size_t) c].name);
            loadedHashes[levelKey (Level::Chain, c)] = rstate::hashVar (captureLevel (Level::Chain, c));
        }
    if (p.level == Level::Global)
        for (auto l : { Level::Chains, Level::Blend })
        {
            loadedNames[levelKey (l, 0)] = p.name;
            loadedHashes[levelKey (l, 0)] = rstate::hashVar (captureLevel (l, 0));
        }
    chainsChanged();
    return true;
}

bool RumbleProcessor::savePreset (Level level, const String& name, int slot, String& error)
{
    if (! presets.save (level, name, captureLevel (level, slot), error))
        return false;
    const auto clean = rpreset::PresetManager::legalName (name);
    if (level == Level::Chain)
    {
        chains[(size_t) slot].name = clean.toStdString();
        engine.postChain (slot, chains[(size_t) slot]);
    }
    loadedNames[levelKey (level, slot)] = clean;
    loadedHashes[levelKey (level, slot)] = rstate::hashVar (captureLevel (level, slot));
    chainsChanged();
    return true;
}

String RumbleProcessor::getPresetName (Level level, int slot) const
{
    if (level == Level::Chain)
        return chains[(size_t) slot].active ? String (chains[(size_t) slot].name) : String ("Empty");
    auto it = loadedNames.find (levelKey (level, slot));
    return it != loadedNames.end() ? it->second : String ("Init");
}

bool RumbleProcessor::isPresetDirty (Level level, int slot) const
{
    if (level == Level::Chain && ! chains[(size_t) slot].active)
        return false;
    auto it = loadedHashes.find (levelKey (level, slot));
    return it != loadedHashes.end() && rstate::hashVar (captureLevel (level, slot)) != it->second;
}

void RumbleProcessor::stepPreset (Level level, int slot, int delta)
{
    const auto list = presets.list (level);
    if (list.empty()) return;
    const auto current = getPresetName (level, slot);
    int index = -1;
    for (int i = 0; i < (int) list.size(); ++i)
        if (list[(size_t) i].name == current) index = i;
    index = index < 0 ? (delta > 0 ? 0 : (int) list.size() - 1)
                      : (index + delta + (int) list.size()) % (int) list.size();
    String error;
    loadPreset (list[(size_t) index], slot, error);
}

//==============================================================================
// Export
//==============================================================================
String RumbleProcessor::exportName (ExportItem item)
{
    static const char* names[] = { "Full Kick", "Punch", "Rumble", "Rumble 1", "Rumble 2", "Rumble 3" };
    return names[(int) item];
}

File RumbleProcessor::renderExport (ExportItem item)
{
    auto rs = makeRenderSettings (currentRate > 0.0 ? currentRate : 48000.0);
    rs.params.monitor = (Monitor) (int) item;
    if (item == ExportItem::Punch)
        for (auto& c : rs.chains) c.active = false;
    const double beat = 60.0 / rs.bpm;
    const auto result = offline::renderSingleHit (rs, beat, 6.0);

    const auto folder = File::getSpecialLocation (File::tempDirectory).getChildFile ("TechnoRumble");
    folder.createDirectory();
    const auto file = folder.getChildFile ("TechnoRumble " + exportName (item) + ".wav");
    file.deleteFile();

    std::unique_ptr<OutputStream> stream (file.createOutputStream().release());
    if (stream == nullptr)
        return {};
    WavAudioFormat wav;
    std::unique_ptr<AudioFormatWriter> writer (wav.createWriterFor (stream.get(), rs.sampleRate, 2, 24, {}, 0));
    if (writer == nullptr)
        return {};
    stream.release();   // the writer owns it now
    const float* channels[] = { result.left.data(), result.right.data() };
    writer->writeFromFloatArrays (channels, 2, result.length());
    writer.reset();
    return file;
}

//==============================================================================
// State
//==============================================================================
var RumbleProcessor::extraState() const
{
    auto* o = new DynamicObject();
    o->setProperty ("version", 1);
    Array<var> cs;
    for (auto& c : chains) cs.add (rstate::chainToVar (c));
    o->setProperty ("chains", cs);
    o->setProperty ("clipCurve", rstate::curveToVar (clipCurve));
    Array<var> lk;
    for (bool b : locks) lk.add (b);
    o->setProperty ("locks", lk);
    o->setProperty ("sample", punchSampleFile.getFullPathName());

    auto* names = new DynamicObject();
    for (auto& [k, v] : loadedNames) names->setProperty (k, v);
    o->setProperty ("presetNames", var (names));

    auto* ui = new DynamicObject();
    ui->setProperty ("tab", currentTab);
    ui->setProperty ("hitRate", hitRateIndex);
    ui->setProperty ("envBand", envelopeBand);
    ui->setProperty ("tips", showTooltips);
    ui->setProperty ("width", editorWidth.load());
    o->setProperty ("ui", var (ui));
    return var (o);
}

void RumbleProcessor::restoreExtraState (const var& v)
{
    if (auto* cs = v.getProperty ("chains", var()).getArray())
        for (int i = 0; i < jmin (kNumChains, cs->size()); ++i)
            chains[(size_t) i] = rstate::chainFromVar ((*cs)[i]);
    postAllChains();
    clipCurve = rstate::curveFromVar (v.getProperty ("clipCurve", var()));
    if (auto* lk = v.getProperty ("locks", var()).getArray())
        for (int i = 0; i < jmin ((int) locks.size(), lk->size()); ++i)
            locks[(size_t) i] = (bool) (*lk)[i];

    const File sample (v.getProperty ("sample", "").toString());
    if (sample.existsAsFile())
    {
        // keep the source parameter as saved (loadPunchSample would switch it to Sample)
        auto* src = apvts.getParameter (rp::ID::punchSource);
        const float saved = src != nullptr ? src->getValue() : 0.0f;
        String err;
        loadPunchSample (sample, err);
        if (src != nullptr) src->setValueNotifyingHost (saved);
    }

    loadedNames.clear();
    loadedHashes.clear();
    if (auto* names = v.getProperty ("presetNames", var()).getDynamicObject())
        for (auto& kv : names->getProperties())
            loadedNames[kv.name.toString()] = kv.value.toString();

    const auto ui = v.getProperty ("ui", var());
    currentTab = jlimit (0, 1, (int) ui.getProperty ("tab", 0));
    hitRateIndex = jlimit (0, 3, (int) ui.getProperty ("hitRate", 1));
    envelopeBand = jlimit (0, 3, (int) ui.getProperty ("envBand", 0));
    showTooltips = (bool) ui.getProperty ("tips", true);
    editorWidth = (int) ui.getProperty ("width", 0);
}

void RumbleProcessor::getStateInformation (MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("extra", JSON::toString (extraState(), true), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void RumbleProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;
    auto tree = ValueTree::fromXml (*xml);
    const auto extra = JSON::parse (tree.getProperty ("extra").toString());
    tree.removeProperty ("extra", nullptr);
    apvts.replaceState (tree);
    restoreExtraState (extra);

    // the restored presets count as "as loaded"
    for (int c = 0; c < kNumChains; ++c)
        loadedHashes[levelKey (Level::Chain, c)] = rstate::hashVar (captureLevel (Level::Chain, c));
    for (auto l : { Level::Global, Level::Chains, Level::Blend })
        if (loadedNames.count (levelKey (l, 0)) > 0)
            loadedHashes[levelKey (l, 0)] = rstate::hashVar (captureLevel (l, 0));

    lastSnapshot = undoSnapshot();
    lastSnapshotText = JSON::toString (lastSnapshot, true);
    undoStack.clear();
    redoStack.clear();
    chainsChanged();
}

//==============================================================================
AudioProcessorEditor* RumbleProcessor::createEditor()
{
   #ifdef RUMBLE_HEADLESS
    return nullptr;
   #else
    return new RumbleEditor (*this);
   #endif
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RumbleProcessor();
}
