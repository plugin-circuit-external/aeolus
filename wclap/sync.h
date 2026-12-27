/*
    What the editor (ui.wasm) and the engine (module.wasm) exchange beside parameters and whole states. Both sides hold a complete
    processor. The editor's never plays: it is what the editor edits and reads.

        edits         UI -> module   what the user changed of the registration: u32 page, u32 number of the message, then for each changed
                                     word u32 index, u32 mask of the changed bits, u32 value
        registration  module -> UI   u32 page and u32 number of the last edits that are in it, then all words
        live          module -> UI   load, voices, levels and held keys, see Live
        panic         UI -> module   ends all sound
        command       UI -> module   a button that changes more than one stop (aeolus::Engine::Command): u32 page, u32 number, u32 command, u32 index.
                                     The module does it itself, so that it can't mix with what the page doesn't know yet

    The registration is all that isn't a parameter, as 32-bit words: channels of the organ, response, step, tuning and scale of the editor, then
    channels, tremulant, couplers and stops of each division, and then the same (without the channels) for each step of the sequencer.
*/

#pragma once

#include "PluginProcessor.h"

#include <wclap_juce/protocol.h>

#include <cstring>
#include <vector>

namespace aeolus_sync
{
enum Frame : uint8_t
{
    kEdits = juce::webclap::protocol::firstPluginType,
    kRegistration,
    kLive,
    kPanic,
    kCommand
};

enum Word
{
    kControlChannels,
    kSwellChannels,
    kResponse,
    kStep,
    kDirty,
    kTuningFrequency,
    kTuningScale,
    kEditorScale,
    kFirstDivision
};

struct Live
{
    float load = 0.0f;
    uint32_t voices = 0;
    float master[2] {};
    float divisions[4][2] {};
    uint32_t keys[4] {};

    bool operator!= (const Live& other) const { return std::memcmp (this, &other, sizeof (Live)) != 0; }
};

using Words = std::vector<uint32_t>;

inline uint32_t bitsOf (float value) { uint32_t bits; std::memcpy (&bits, &value, 4); return bits; }
inline float floatOf (uint32_t bits) { float value; std::memcpy (&value, &bits, 4); return value; }

inline Words read (AeolusAudioProcessor& processor)
{
    auto& engine = processor.getEngine();
    auto& sequencer = *engine.getSequencer();
    const auto& global = *aeolus::EngineGlobal::getInstance();

    Words words { (uint32_t) engine.getMIDIControlChannelsMask(), (uint32_t) engine.getMIDISwellChannelsMask(), (uint32_t) engine.getReverbIR(),
                  (uint32_t) sequencer.getCurrentStep(), sequencer.isCurrentStepDirty() ? 1u : 0u, bitsOf (global.getTuningFrequency()),
                  (uint32_t) global.getScale().getType(), bitsOf (global.getUIScalingFactor()) };

    for (int d = 0; d < engine.getDivisionCount(); ++d)
    {
        auto& division = *engine.getDivisionByIndex (d);
        uint32_t links = 0, stops = 0;
        for (int i = 0; i < division.getLinksCount(); ++i)
            links |= division.isLinkEnabled (i) ? 1u << i : 0u;
        for (int i = 0; i < division.getStopsCount(); ++i)
            stops |= division.isStopEnabled (i) ? 1u << i : 0u;
        words.insert (words.end(), { (uint32_t) division.getMIDIChannelsMask(), division.isTremulantEnabled() ? 1u : 0u, links, stops });
    }

    for (int s = 0; s < sequencer.getStepsCount(); ++s)
        for (auto& division : sequencer.getStep (s).divisions)
        {
            uint32_t word = division.tremulant ? 1u << 24 : 0u;
            for (size_t i = 0; i < division.links.size(); ++i)
                word |= division.links[i] ? 1u << (16 + i) : 0u;
            for (size_t i = 0; i < division.stops.size(); ++i)
                word |= division.stops[i] ? 1u << i : 0u;
            words.push_back (word);
        }

    return words;
}

/** Sets what differs. */
inline void write (AeolusAudioProcessor& processor, const Words& words)
{
    auto& engine = processor.getEngine();
    auto& sequencer = *engine.getSequencer();
    auto& global = *aeolus::EngineGlobal::getInstance();
    const auto old = read (processor);

    if (words.size() != old.size())
        return;

    const auto changed = [&] (size_t i) { return words[i] != old[i]; };

    if (changed (kControlChannels)) engine.setMIDIControlChannelsMask ((int) (words[kControlChannels] & 0xffff));
    if (changed (kSwellChannels))   engine.setMIDISwellChannelsMask ((int) (words[kSwellChannels] & 0xffff));
    if (changed (kResponse))        engine.postReverbIR ((int) words[kResponse]);

    if (changed (kTuningFrequency) || changed (kTuningScale))
        global.restoreTuning (floatOf (words[kTuningFrequency]), (int) words[kTuningScale]);

    if (const auto scale = floatOf (words[kEditorScale]); changed (kEditorScale) && scale >= aeolus::UI_SCALING_MIN && scale <= aeolus::UI_SCALING_MAX)
        global.setUIScalingFactor (scale);

    size_t next = kFirstDivision;

    for (int d = 0; d < engine.getDivisionCount(); ++d, next += 4)
    {
        auto& division = *engine.getDivisionByIndex (d);
        if (changed (next))     division.setMIDIChannelsMask ((int) (words[next] & 0xffff));
        if (changed (next + 1)) division.setTremulantEnabled (words[next + 1] != 0);
        for (int i = 0; i < division.getLinksCount(); ++i)
            if (((words[next + 2] ^ old[next + 2]) >> i & 1) != 0)
                division.enableLink (i, (words[next + 2] >> i & 1) != 0);
        for (int i = 0; i < division.getStopsCount(); ++i)
            if (((words[next + 3] ^ old[next + 3]) >> i & 1) != 0)
                division.enableStop (i, (words[next + 3] >> i & 1) != 0);
    }

    bool stepsChanged = false;

    for (int s = 0; s < sequencer.getStepsCount(); ++s)
        for (auto& division : sequencer.getStep (s).divisions)
        {
            if (changed (next))
            {
                stepsChanged = true;
                division.tremulant = (words[next] >> 24 & 1) != 0;
                for (size_t i = 0; i < division.links.size(); ++i)
                    division.links[i] = (words[next] >> (16 + i) & 1) != 0;
                for (size_t i = 0; i < division.stops.size(); ++i)
                    division.stops[i] = (words[next] >> i & 1) != 0;
            }
            ++next;
        }

    if (stepsChanged)
        sequencer.wantPipes();

    // At last: every change above makes the step dirty
    if (words != old && words[kStep] < (uint32_t) sequencer.getStepsCount())
        sequencer.showCurrentStep ((int) words[kStep], words[kDirty] != 0);
}
} // namespace aeolus_sync
