#pragma once

#include "Modules.h"
#include <memory>
#include <string>
#include <vector>

namespace rumble
{
    //==============================================================================
    /** Plain data describing one module in a chain (what presets store). */
    struct ModuleSpec
    {
        ModuleType type = ModuleType::Reverb;
        bool bypassed = false;
        std::array<float, kMaxParams> values {};

        static ModuleSpec make (ModuleType t)
        {
            ModuleSpec m;
            m.type = t;
            const auto& info = moduleInfo (t);
            for (int i = 0; i < kMaxParams; ++i)
                m.values[(size_t) i] = (float) info.params[(size_t) i].def;
            return m;
        }

        bool operator== (const ModuleSpec& o) const noexcept { return type == o.type && bypassed == o.bypassed && values == o.values; }
        bool operator!= (const ModuleSpec& o) const noexcept { return ! (*this == o); }
    };

    /** Plain data describing a whole rumble chain. */
    struct ChainSpec
    {
        bool active = false;           // false: the slot is empty ("Add chain")
        std::string name = "Init";     // the chain preset it came from
        std::uint32_t seed = 0;        // the randomiser seed (0 = not random)
        float trimDb = 0.0f;           // loudness normalisation (set by the randomiser)
        std::vector<ModuleSpec> modules;

        /** The default chain: Reverb -> EQ/Filter (rumble low pass). */
        static ChainSpec init();

        bool operator== (const ChainSpec& o) const noexcept
        {
            return active == o.active && name == o.name && seed == o.seed && trimDb == o.trimDb && modules == o.modules;
        }
        bool operator!= (const ChainSpec& o) const noexcept { return ! (*this == o); }
    };

    //==============================================================================
    /**
        The running form of a ChainSpec. Built (allocations) on the message thread, then handed
        to the audio thread. Module values and bypass are atomics, so knob moves never rebuild
        the chain; only structural edits (add / remove / reorder / randomise) do.
    */
    class ChainDsp
    {
    public:
        ChainDsp (const ChainSpec&, double sampleRate, int maxBlock);

        /** Processes in place (the chain's input is the punch). Includes trim and the
            low-end safety filter. 'numSamples' must be <= maxBlock. */
        void process (float* left, float* right, int numSamples, const ProcessContext&) noexcept;
        void reset() noexcept;

        bool isActive() const noexcept                 { return active; }
        int numModules() const noexcept                { return (int) modules.size(); }
        Module& module (int i) noexcept                { return *modules[(size_t) i]; }

        std::atomic<float> trimDb { 0.0f };
        std::uint64_t seq = 0;     // set by HandOver

        static constexpr double kSafetyHz = 28.0;   // low-end safety high pass at the end of every chain

    private:
        bool active;
        double fs;
        std::vector<std::unique_ptr<Module>> modules;
        std::vector<Smoother> wet;
        std::vector<char> idle;
        std::vector<float> dryL, dryR;
        std::array<std::array<Biquad, 2>, 2> safety;
        Smoother trim;
    };

    //==============================================================================
    /**
        Lock-free hand-over of objects from the message thread to the audio thread with deferred
        deletion. The message thread owns every object; the audio thread only borrows them.
          message: post (unique_ptr)  ...  collectGarbage() (timer)
          audio:   adopt() at the start of a block, release previous when its fade is done.
        An object is deleted only once it is older than every object the audio thread may use.
    */
    template <typename T>
    class HandOver
    {
    public:
        // ---- message thread ----
        T* post (std::unique_ptr<T> item)
        {
            item->seq = ++nextSeq;
            T* raw = item.get();
            owned.push_back (std::move (item));
            if (T* superseded = pending.exchange (raw))
                erase (superseded);   // the audio thread never saw it
            latest = raw;
            return raw;
        }

        T* getLatest() const noexcept { return latest; }

        void collectGarbage()
        {
            const auto minInUse = oldestInUse.load (std::memory_order_acquire);
            const T* p = pending.load (std::memory_order_acquire);
            for (size_t i = 0; i < owned.size();)
            {
                auto* item = owned[i].get();
                if (item != latest && item != p && item->seq < minInUse)
                    owned.erase (owned.begin() + (long) i);
                else
                    ++i;
            }
        }

        // ---- audio thread ----
        /** Returns the newly posted object (or nullptr). 'current' and 'previous' are the
            objects the caller is using; they stay valid until the caller stops using them. */
        T* adopt (T* current, T* previous) noexcept
        {
            T* fresh = pending.exchange (nullptr, std::memory_order_acq_rel);
            if (fresh != nullptr)
                publish (fresh, current);   // 'current' becomes the fading-out one
            else
                publish (current, previous);
            return fresh;
        }

        void publish (T* current, T* previous) noexcept
        {
            std::uint64_t m = current != nullptr ? current->seq : ~std::uint64_t (0);
            if (previous != nullptr) m = std::min (m, previous->seq);
            if (current == nullptr && previous == nullptr) m = 0;
            oldestInUse.store (m, std::memory_order_release);
        }

    private:
        void erase (T* item)
        {
            for (size_t i = 0; i < owned.size(); ++i)
                if (owned[i].get() == item)
                {
                    owned.erase (owned.begin() + (long) i);
                    return;
                }
        }

        std::vector<std::unique_ptr<T>> owned;
        std::atomic<T*> pending { nullptr };
        std::atomic<std::uint64_t> oldestInUse { 0 };
        T* latest = nullptr;
        std::uint64_t nextSeq = 0;
    };

    //==============================================================================
    /** Rule-based, seedable chain generator. Rules:
          - every chain contains a reverb (the rumble tail);
          - a filter always comes after a distortion;
          - a gain module, if any, is last;
          - musical ranges for every parameter.
        The caller then normalises the loudness (OfflineRenderer::normaliseChain) and the
        engine adds the low-end safety filter. Same seed = same chain. */
    ChainSpec randomiseChain (std::uint32_t seed);
}
