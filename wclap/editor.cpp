/*
    Aeolus's editor as ui.wasm.

    The original editor runs on the original's processor, which never plays here. The kit's bridge carries the parameters and states, sync.h
    the rest: stops, couplers, the sequencer, tuning, levels and keys.

    The exports at the end are called from webclap-ui.js.
*/

#include <emscripten.h>

#include <wclap_juce/editor.h>
#include <wclap_juce/editor_bridge.h>

#include "WebFonts.h"
#include "sync.h"

EM_JS (void, wclap_js_send, (const void* data, int size), {
    const host = Module["webclapHost"];
    if (host && host.send) host.send (HEAPU8.slice (data, data + size));
});

namespace
{
void sendToHost (const void* data, size_t size) { wclap_js_send (data, (int) size); }

struct App : private juce::MidiKeyboardState::Listener
{
    App()
    {
        keyboard.addListener (this);
        processor.getEngine().onCommand = [this] (aeolus::Engine::Command command, int index, bool done) { sendCommand (command, index, done); };
        bridge.onPluginFrame = [this] (juce::uint8 type, const juce::uint8* payload, size_t size) { receiveFrame (type, payload, size); };
        bridge.onRemoteState = [this]
        {
            known = aeolus_sync::read (processor); // the module has it
            latest.clear();
        };
        bridge.sendHello();
    }

    void createEditor()
    {
        editor.reset (processor.createEditorIfNeeded());

        // As a host's window: the editor sets its own size as a scale and resizes what it is in
        holder.addAndMakeVisible (*editor);
        holder.setSize (editor->getBoundsInParent().getWidth(), editor->getBoundsInParent().getHeight());
        lastWidth = holder.getWidth();
        lastHeight = holder.getHeight();
        juce::webclap::setDesktop (lastWidth, lastHeight, pixelRatio);

        holder.addToDesktop (0);
        holder.setVisible (true);
        bridge.sendResize (lastWidth, lastHeight);
    }

    void tick (double timeMs)
    {
        now = timeMs;
        if (startTime < 0)
            startTime = timeMs;

        // Without an answer from the module after a second, it shows the defaults
        if (editor == nullptr && ((bridge.getSnapshotsReceived() > 0 && hasRegistration) || timeMs - startTime > 1000.0))
            createEditor();

        if (editor != nullptr && (holder.getWidth() != lastWidth || holder.getHeight() != lastHeight))
        {
            lastWidth = holder.getWidth();
            lastHeight = holder.getHeight();
            bridge.sendResize (lastWidth, lastHeight);
        }

        bridge.flush();
        sendEdits();

        // What the module has is shown when it contains all edits of this page. If another page's edits hide the answer, a second later.
        if (! latest.empty() && (acknowledged == number || timeMs - lastEdit > 1000.0))
        {
            aeolus_sync::write (processor, latest);
            known = aeolus_sync::read (processor);
            latest.clear();
        }

        if (processor.takePanicRequest())
            bridge.sendPluginFrame (aeolus_sync::kPanic, nullptr, 0);
    }

    juce::ScopedJuceInitialiser_GUI juce;
    AeolusAudioProcessor processor;
    juce::webclap::ProcessorBridge bridge { processor, sendToHost };
    juce::Component holder;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    double pixelRatio = 1.0;

private:
    /** The module does the same with what it has. What this page makes of it is only shown until the answer comes. */
    void sendCommand (aeolus::Engine::Command command, int index, bool done)
    {
        if (! done)
            return sendEdits(); // what was changed before it

        const uint32_t words[] { page, ++number, (uint32_t) command, (uint32_t) index };
        bridge.sendPluginFrame (aeolus_sync::kCommand, reinterpret_cast<const juce::uint8*> (words), sizeof (words));
        known = aeolus_sync::read (processor);
        latest.clear();
        lastEdit = now;
    }

    void sendEdits()
    {
        auto words = aeolus_sync::read (processor);
        if (words == known)
            return;

        aeolus_sync::Words edits { page, ++number };
        for (uint32_t i = 0; i < words.size(); ++i)
        {
            // Couplers and stops one by one, the rest as a whole. The step's state always, as every change sets it at the other end.
            const auto isStep = i >= aeolus_sync::kFirstDivision + 4 * (uint32_t) processor.getEngine().getDivisionCount();
            const auto isBits = ! isStep && i >= aeolus_sync::kFirstDivision && (i - aeolus_sync::kFirstDivision) % 4 >= 2;
            const auto mask = isBits ? words[i] ^ known[i] : (words[i] != known[i] || i == aeolus_sync::kDirty ? ~0u : 0u);
            if (mask != 0)
                edits.insert (edits.end(), { i, mask, words[i] });
        }

        bridge.sendPluginFrame (aeolus_sync::kEdits, reinterpret_cast<const juce::uint8*> (edits.data()), edits.size() * 4);
        known = std::move (words);
        latest.clear();
        lastEdit = now;
    }

    void receiveFrame (juce::uint8 type, const juce::uint8* payload, size_t size)
    {
        if (type == aeolus_sync::kRegistration && size > 8 && size % 4 == 0)
        {
            uint32_t answer[2];
            std::memcpy (answer, payload, 8);
            if (answer[0] == page)
                acknowledged = answer[1];

            latest.resize (size / 4 - 2);
            std::memcpy (latest.data(), payload + 8, latest.size() * 4);
            hasRegistration = true;
        }

        if (type == aeolus_sync::kLive && size == sizeof (aeolus_sync::Live))
        {
            aeolus_sync::Live live;
            std::memcpy (&live, payload, size);
            auto& engine = processor.getEngine();
            processor.showProcessLoad (live.load);
            engine.getVoicePool().showNumberOfActiveVoices ((int) live.voices);
            engine.getVolumeLevel().left.show (live.master[0]);
            engine.getVolumeLevel().right.show (live.master[1]);
            for (int d = 0; d < juce::jmin (4, engine.getDivisionCount()); ++d)
            {
                engine.getDivisionByIndex (d)->volumeLevel().left.show (live.divisions[d][0]);
                engine.getDivisionByIndex (d)->volumeLevel().right.show (live.divisions[d][1]);
            }

            for (int note = 0; note < 128; ++note)
                if (const bool down = (live.keys[note / 32] >> (note % 32) & 1) != 0; down != keyboard.isNoteOn (shownChannel, note))
                {
                    if (down)
                        keyboard.noteOn (shownChannel, note, 1.0f);
                    else
                        keyboard.noteOff (shownChannel, note, 0.0f);
                }
        }
    }

    // The editor's keyboard plays on channel 1. The keys that the module holds are shown on another one, and not sent back.
    static constexpr int shownChannel = 2;

    void handleNoteOn (juce::MidiKeyboardState*, int channel, int note, float velocity) override
    {
        if (channel != shownChannel)
            bridge.sendMidi (juce::MidiMessage::noteOn (channel, note, velocity));
    }

    void handleNoteOff (juce::MidiKeyboardState*, int channel, int note, float velocity) override
    {
        if (channel != shownChannel)
            bridge.sendMidi (juce::MidiMessage::noteOff (channel, note, velocity));
    }

    juce::MidiKeyboardState& keyboard { processor.getEngine().getMidiKeyboardState() };
    aeolus_sync::Words known { aeolus_sync::read (processor) }, latest;
    const uint32_t page = (uint32_t) juce::Random::getSystemRandom().nextInt();
    uint32_t number = 0, acknowledged = 0;
    int lastWidth = 0, lastHeight = 0;
    double startTime = -1.0, lastEdit = 0.0, now = 0.0;
    bool hasRegistration = false;
};

App* app = nullptr;
} // namespace

extern "C"
{
EMSCRIPTEN_KEEPALIVE void wclap_ui_set_screen (int width, int height)
{
    juce::webclap::setScreenSize (width, height);
}

EMSCRIPTEN_KEEPALIVE int wclap_ui_init (double pixelRatio)
{
    if (app != nullptr)
        return 1;

    juce::webclap::registerFont (WebFonts::DejaVuSans_ttf, (size_t) WebFonts::DejaVuSans_ttfSize, true);
    juce::webclap::setDesktop (16, 16, pixelRatio);
    app = new App();
    app->pixelRatio = pixelRatio;
    return 1;
}

/** Returns the number of dirty rectangles to copy to the canvas. */
EMSCRIPTEN_KEEPALIVE int wclap_ui_frame (double timeMs)
{
    if (app == nullptr)
        return 0;

    const auto changed = juce::webclap::tick (timeMs);
    app->tick (timeMs);

    return changed ? (int) juce::webclap::getDirtyRects().size() : 0;
}

EMSCRIPTEN_KEEPALIVE void wclap_ui_set_desktop (int width, int height, double pixelRatio)
{
    if (app != nullptr)
        app->pixelRatio = pixelRatio;

    juce::webclap::setDesktop (width, height, pixelRatio);
}

EMSCRIPTEN_KEEPALIVE const uint8_t* wclap_ui_framebuffer() { return juce::webclap::getFramebuffer(); }
EMSCRIPTEN_KEEPALIVE int wclap_ui_framebuffer_width()      { return juce::webclap::getFramebufferWidth(); }
EMSCRIPTEN_KEEPALIVE int wclap_ui_framebuffer_height()     { return juce::webclap::getFramebufferHeight(); }

/** x, y, width, height per rectangle, physical pixels. */
EMSCRIPTEN_KEEPALIVE const int* wclap_ui_dirty_rects()
{
    return reinterpret_cast<const int*> (juce::webclap::getDirtyRects().data());
}

EMSCRIPTEN_KEEPALIVE void wclap_ui_mouse (int type, float x, float y, int buttons, int modifiers)
{
    juce::webclap::mouse ((juce::webclap::MouseEventType) type, x, y, buttons, modifiers);
}

EMSCRIPTEN_KEEPALIVE int wclap_ui_wheel (float x, float y, float deltaX, float deltaY, int isSmooth, int modifiers)
{
    return juce::webclap::wheel (x, y, deltaX, deltaY, isSmooth != 0, modifiers) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE int wclap_ui_key (int isDown, int keyCode, int textCharacter, int modifiers)
{
    return juce::webclap::key (isDown != 0, keyCode, (juce::juce_wchar) textCharacter, modifiers) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE void wclap_ui_focus (int hasFocus) { juce::webclap::focus (hasFocus != 0); }

EMSCRIPTEN_KEEPALIVE void wclap_ui_clipboard (const char* utf8)
{
    juce::webclap::setClipboardText (juce::String::fromUTF8 (utf8));
}

/** A protocol frame from the DSP side (relayed by the host). */
EMSCRIPTEN_KEEPALIVE void wclap_ui_receive (const uint8_t* data, int size)
{
    if (app != nullptr)
        app->bridge.receive (data, (size_t) size);
}

/** Parameter list as JSON, for test hosts that have no DSP module to ask. Not part of the protocol. */
EMSCRIPTEN_KEEPALIVE const char* wclap_ui_describe()
{
    static std::string json;

    if (app == nullptr)
        return "[]";

    juce::Array<juce::var> list;

    for (auto* parameter : app->processor.getParameters())
    {
        auto* object = new juce::DynamicObject();
        object->setProperty ("id", (juce::int64) juce::webclap::ProcessorBridge::clapIdFor (*parameter));
        object->setProperty ("name", parameter->getName (64));
        object->setProperty ("value", parameter->getValue());
        object->setProperty ("text", parameter->getCurrentValueAsText());
        list.add (juce::var (object));
    }

    json = juce::JSON::toString (juce::var (list), true).toStdString();
    return json.c_str();
}

/** Display text for a normalised value, for the same test hosts. */
EMSCRIPTEN_KEEPALIVE const char* wclap_ui_value_text (uint32_t clapId, double value)
{
    static std::string text;

    if (app == nullptr)
        return "";

    if (auto* parameter = app->bridge.findParameter (clapId))
        text = parameter->getText ((float) value, 32).toStdString();
    else
        text.clear();

    return text.c_str();
}
}
