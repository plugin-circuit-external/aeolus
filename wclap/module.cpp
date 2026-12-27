// Aeolus as module.wasm: the original's processor without its editor, wrapped by circuit-forge's plugin.cpp. OrganPage is the module's
// end of sync.h, and lets the engine generate pipes and reverbs on the main thread.

#include <wclap_juce/plugin.h>

#include <clap/plugin-features.h>

#include "sync.h"

namespace
{
/** Milliseconds per call. Without threads the main thread's work holds up the audio. */
#ifdef __wasm_atomics__
constexpr double mainThreadBudget = 8.0;
#else
constexpr double mainThreadBudget = 1.0;
#endif

AeolusAudioProcessor& organ (juce::AudioProcessor& processor) { return static_cast<AeolusAudioProcessor&> (processor); }

struct OrganPage final : wclap_juce::PageExtension
{
    void opened() override
    {
        sent.clear();
        sentLive.voices = ~0u;
    }

    void receive (juce::AudioProcessor& processor, uint8_t type, const void* payload, size_t size) override
    {
        if (type == aeolus_sync::kPanic)
            organ (processor).panic();

        if (type == aeolus_sync::kCommand && size == 16)
        {
            uint32_t words[4];
            std::memcpy (words, payload, size);
            page = words[0];
            number = words[1];
            sent.clear(); // the answer
            if (words[2] <= (uint32_t) aeolus::Engine::Command::CancelAll)
                organ (processor).getEngine().perform ((aeolus::Engine::Command) words[2], (int) words[3]);
            pageEditedState = true;
        }

        if (type != aeolus_sync::kEdits || size < 8 || size % 4 != 0)
            return;

        aeolus_sync::Words edits (size / 4);
        std::memcpy (edits.data(), payload, size);
        page = edits[0];
        number = edits[1];
        sent.clear(); // the answer

        auto words = aeolus_sync::read (organ (processor));
        for (size_t i = 2; i + 3 <= edits.size(); i += 3)
            if (edits[i] < words.size())
                words[edits[i]] = (words[edits[i]] & ~edits[i + 1]) | (edits[i + 2] & edits[i + 1]);

        aeolus_sync::write (organ (processor), words);
        pageEditedState = true;
    }

    void update (juce::AudioProcessor& processor, const Sender& send) override
    {
        auto& proc = organ (processor);

        if (auto words = aeolus_sync::read (proc); words != sent)
        {
            sent = std::move (words);
            aeolus_sync::Words frame { page, number };
            frame.insert (frame.end(), sent.begin(), sent.end());
            send (aeolus_sync::kRegistration, frame.data(), frame.size() * 4);
        }

        // Without blocks the last levels would stand still
        const auto blocks = proc.getBlockCount();
        updatesWithoutBlock = blocks == lastBlocks ? std::min (updatesWithoutBlock + 1, 100) : 0;
        lastBlocks = blocks;
        const bool runs = updatesWithoutBlock < 10;

        auto& engine = proc.getEngine();
        aeolus_sync::Live live;
        live.voices = (uint32_t) proc.getActiveVoiceCount();
        for (int note = 0; note < 128; ++note)
            live.keys[note / 32] |= engine.isKeyDown (note) ? 1u << (note % 32) : 0u;

        if (runs)
        {
            live.load = proc.getProcessLoad();
            live.master[0] = engine.getVolumeLevel().left.getPeakLevel();
            live.master[1] = engine.getVolumeLevel().right.getPeakLevel();
            for (int d = 0; d < std::min (4, engine.getDivisionCount()); ++d)
            {
                live.divisions[d][0] = engine.getDivisionByIndex (d)->volumeLevel().left.getPeakLevel();
                live.divisions[d][1] = engine.getDivisionByIndex (d)->volumeLevel().right.getPeakLevel();
            }
        }

        if (live != sentLive)
        {
            sentLive = live;
            send (aeolus_sync::kLive, &live, sizeof (live));
        }
    }

    void runMainThread (juce::AudioProcessor& processor) override { organ (processor).continueOnMainThread (mainThreadBudget); }
    bool needsMainThread (juce::AudioProcessor& processor) const noexcept override { return organ (processor).needsMainThread(); }

private:
    aeolus_sync::Words sent;
    aeolus_sync::Live sentLive;
    uint32_t page = 0, number = 0, lastBlocks = 0;
    int updatesWithoutBlock = 0;
};
} // namespace

std::unique_ptr<wclap_juce::PageExtension> wclap_juce::createPageExtension() { return std::make_unique<OrganPage>(); }

const wclap_juce::PluginInfo& wclap_juce::getPluginInfo()
{
    // Id as in the original's own CLAP. Its second feature, "virtual analog", isn't one that CLAP knows.
    static const char* const features[] = { CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER, nullptr };

    static const PluginInfo info {
        "com.ArthurBenilov.Aeolus",
        "Aeolus",
        "Arthur Benilov",
        "https://github.com/Archie3d/aeolus_plugin",
        JucePlugin_VersionString,
        "Pipe organ emulator using additive synthesis",
        features,
        "/ui/index.html",
        1420,
        640
    };

    return info;
}
