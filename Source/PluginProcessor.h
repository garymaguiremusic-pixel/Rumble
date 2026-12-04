#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Parameters.h"
#include "DSP/OfflineRenderer.h"
#include "State/ChainState.h"
#include "State/PresetManager.h"

//==============================================================================
/** What the displays show, rendered offline from the current settings on a background
    thread, so they update even with the transport stopped. Waveforms are one beat long,
    starting at a hit, in the steady state (the previous hits' tails included). */
struct PreviewData
{
    static constexpr int kSpectrumPoints = 256;

    double sampleRate = 32000.0;
    int beatSamples = 0;
    std::vector<float> full, punch, rumble;                       // mono, one beat
    std::array<std::vector<float>, rumble::kNumChains> chains;   // each chain on its own (processing + ducking)
    std::vector<float> spectrumFull, spectrumRumble;              // dB, log-spaced 20 Hz .. 16 kHz
    float peakFull = 0.0f;

    static double spectrumFreq (int i) noexcept { return 20.0 * std::pow (800.0, (double) i / (kSpectrumPoints - 1)); }
};

//==============================================================================
class RumbleProcessor : public juce::AudioProcessor,
                        public juce::ChangeBroadcaster,
                        private juce::Timer,
                        private juce::AsyncUpdater
{
public:
    RumbleProcessor();
    ~RumbleProcessor() override;

    // AudioProcessor ------------------------------------------------------------------
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                     { return true; }
    const juce::String getName() const override         { return "TechnoRumble"; }
    bool acceptsMidi() const override                   { return true; }
    bool producesMidi() const override                  { return false; }
    bool isMidiEffect() const override                  { return false; }
    double getTailLengthSeconds() const override        { return 4.0; }
    int getNumPrograms() override                       { return 1; }
    int getCurrentProgram() override                    { return 0; }
    void setCurrentProgram (int) override               {}
    const juce::String getProgramName (int) override    { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;

    // Chains (message thread) ------------------------------------------------------------
    const rumble::ChainSpec& getChain (int slot) const   { return chains[(size_t) slot]; }
    void setChain (int slot, rumble::ChainSpec, bool normalise = false);
    void setModuleValue (int slot, int module, int param, float value);
    void setModuleBypass (int slot, int module, bool bypassed);
    void addModule (int slot, rumble::ModuleType, int insertAt = -1);
    void removeModule (int slot, int module);
    void moveModule (int slot, int from, int to);
    void randomiseChain (int slot);
    void addChain (int slot);
    void removeChain (int slot);
    void copyChain (int slot);
    void pasteChain (int slot);
    bool canPasteChain() const                            { return clipboard.has_value(); }
    int numActiveChains() const;

    // Punch sample ----------------------------------------------------------------------
    bool loadPunchSample (const juce::File&, juce::String& error);
    void clearPunchSample();
    juce::String getPunchSampleName() const;
    bool hasCapturedKick() const                          { return capturedKick != nullptr; }
    void previewHit();   // the "audition" button: one hit through the live engine

    // Clip curve ---------------------------------------------------------------------------
    const rumble::ClipCurve& getClipCurve() const        { return clipCurve; }
    void setClipCurve (const rumble::ClipCurve&);

    // Locks ------------------------------------------------------------------------------------
    enum class Lock { Chains = 0, Chain1, Chain2, Chain3, Processing, Blend, Count };
    bool isLocked (Lock l) const                          { return locks[(size_t) l]; }
    void setLocked (Lock, bool);
    static Lock chainLock (int slot)                      { return (Lock) ((int) Lock::Chain1 + slot); }

    // Presets ------------------------------------------------------------------------------------
    rpreset::PresetManager presets;
    juce::var captureLevel (rpreset::Level, int slot = 0) const;
    void applyLevel (rpreset::Level, const juce::var& data, int slot = 0);
    bool loadPreset (const rpreset::Preset&, int slot, juce::String& error);
    bool savePreset (rpreset::Level, const juce::String& name, int slot, juce::String& error);
    juce::String getPresetName (rpreset::Level, int slot = 0) const;
    bool isPresetDirty (rpreset::Level, int slot = 0) const;
    /** Steps to the previous / next preset of the level (wraps). */
    void stepPreset (rpreset::Level, int slot, int delta);

    // Previews -------------------------------------------------------------------------------------
    std::shared_ptr<const PreviewData> getPreview() const;
    int getPreviewVersion() const noexcept                { return previewVersion.load(); }
    rumble::RenderSettings makeRenderSettings (double sampleRate) const;

    // Export -------------------------------------------------------------------------------------------
    enum class ExportItem { Full = 0, Punch, Rumble, Rumble1, Rumble2, Rumble3 };
    static juce::String exportName (ExportItem);
    juce::File renderExport (ExportItem);

    // Undo ---------------------------------------------------------------------------------------------
    void undo();
    void redo();
    bool canUndo() const                                  { return ! undoStack.empty(); }
    bool canRedo() const                                  { return ! redoStack.empty(); }

    // Live info for the UI ----------------------------------------------------------------------------
    double getHostBpm() const noexcept                    { return hostBpm.load(); }
    int getHitCount() const noexcept                      { return engine.hitCounter.load(); }
    bool isSidechainConnected() const;
    int readAnalyser (float* dest, int maxSamples);
    double getCurrentSampleRate() const noexcept          { return currentRate; }
    float getOutputPeak() noexcept                        { return outputPeak.exchange (0.0f); }

    // UI state (saved with the plugin) ------------------------------------------------------------------
    std::atomic<int> editorWidth { 0 };
    int currentTab = 0;          // 0 chains, 1 blend
    int hitRateIndex = 1;        // preview / sync grid: 1/8, 1/4, 1/2, 1 bar
    int envelopeBand = 0;        // which ducking envelope the Blend tab edits
    bool showTooltips = true;
    static juce::StringArray hitRateNames()               { return { "1/8 sync", "1/4 sync", "1/2 sync", "1 bar" }; }
    double hitRateBeats() const;
    void uiStateChanged()                                 { requestPreview(); }

    /** Sends a change message and schedules new previews (call after any chain edit). */
    void chainsChanged();

private:
    void timerCallback() override;
    void handleAsyncUpdate() override;
    void postAllChains();
    void requestPreview();
    juce::var captureParams (std::function<bool (const juce::String&)> include) const;
    void applyParams (const juce::var& values, std::function<bool (const juce::String&)> include);
    void applyChainVar (int slot, const juce::var& chainVar);
    juce::var undoSnapshot() const;
    void restoreSnapshot (const juce::var&);
    juce::var extraState() const;
    void restoreExtraState (const juce::var&);
    juce::String levelKey (rpreset::Level, int slot) const;

    class PreviewThread;
    std::unique_ptr<PreviewThread> previewThread;

    rumble::RumbleEngine engine;
    rp::ParamCache cache;
    std::array<rumble::ChainSpec, rumble::kNumChains> chains;
    std::optional<rumble::ChainSpec> clipboard;
    rumble::ClipCurve clipCurve = rumble::defaultClipCurve();
    std::array<bool, (size_t) Lock::Count> locks {};

    std::shared_ptr<const rumble::SampleData> punchSample, capturedKick;
    juce::File punchSampleFile;
    juce::AudioFormatManager formats;

    std::atomic<double> hostBpm { 120.0 };
    double currentRate = 48000.0;
    std::atomic<int> pendingLatency { rumble::Oversampler4x::kLatency };
    int reportedLatency = -1;
    std::atomic<bool> previewHitRequested { false };
    std::atomic<float> outputPeak { 0.0f };
    std::vector<float> monoScratch;

    // analyser FIFO (audio -> UI)
    juce::AbstractFifo analyserFifo { 16384 };
    std::vector<float> analyserBuffer = std::vector<float> (16384, 0.0f);

    // preview change detection
    std::vector<float> lastParamValues;
    int chainsVersion = 0, lastChainsVersion = -1;
    double lastPreviewBpm = 0.0;
    int lastHitRate = -1;
    bool previewDirty = true;
    std::atomic<int> previewVersion { 0 };

    // presets: loaded names and the state hash at load (for the "*" marker)
    std::map<juce::String, juce::String> loadedNames;
    std::map<juce::String, juce::int64> loadedHashes;

    // undo
    std::vector<juce::var> undoStack, redoStack;
    juce::String lastSnapshotText;
    juce::var lastSnapshot;
    int undoCountdown = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RumbleProcessor)
};
