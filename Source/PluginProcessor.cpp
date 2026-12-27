// ----------------------------------------------------------------------------
//
//  Copyright (C) 2021 Arthur Benilov <arthur.benilov@gmail.com>
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License as published by
//  the Free Software Foundation; either version 3 of the License, or
//  (at your option) any later version.
//
//  This program is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//  GNU General Public License for more details.
//
//  You should have received a copy of the GNU General Public License
//  along with this program.  If not, see <http://www.gnu.org/licenses/>.
//
// ----------------------------------------------------------------------------

#include <chrono>
#include <limits>

#include "aeolus/globals.h"
#include "PluginProcessor.h"

#if !AEOLUS_NO_EDITOR
#   include "PluginEditor.h"
#endif

using namespace juce;

//==============================================================================
AeolusAudioProcessor::AeolusAudioProcessor()
    : AudioProcessor(getBusesProperties())
    , _engine{}
    , _parameters(*this)
    , _processLoad{0.0f}
    , _panicRequest{false}
{
    _engine.getMidiKeyboardState().addListener(this);

    aeolus::EngineGlobal::getInstance()->registerProcessorProxy(this);
}

AeolusAudioProcessor::~AeolusAudioProcessor()
{
    // If we don't do this there is a leaked AccessibilityHandler instance detected.
    _engine.getMidiKeyboardState().removeListener(this);

    aeolus::EngineGlobal::getInstance()->unregisterProcessorProxy(this);
}

//==============================================================================
const juce::String AeolusAudioProcessor::getName() const
{
    return JucePlugin_Name;
}

bool AeolusAudioProcessor::acceptsMidi() const
{
   #if JucePlugin_WantsMidiInput
    return true;
   #else
    return false;
   #endif
}

bool AeolusAudioProcessor::producesMidi() const
{
   #if JucePlugin_ProducesMidiOutput
    return true;
   #else
    return false;
   #endif
}

bool AeolusAudioProcessor::isMidiEffect() const
{
   #if JucePlugin_IsMidiEffect
    return true;
   #else
    return false;
   #endif
}

double AeolusAudioProcessor::getTailLengthSeconds() const
{
    return _engine.getReverbLengthInSeconds();
}

int AeolusAudioProcessor::getNumPrograms()
{
    // NB: some hosts don't cope very well if you tell them there are 0 programs,
    // so this should be at least 1, even if you're not really implementing programs.
    return jmax(1, _engine.getSequencer()->getStepsCount());
}

int AeolusAudioProcessor::getCurrentProgram()
{
    return _engine.getSequencer()->getCurrentStep();
}

void AeolusAudioProcessor::setCurrentProgram(int index)
{
    if (index >= 0 && index < _engine.getSequencer()->getStepsCount())
        _engine.getSequencer()->setStep(index);
}

const juce::String AeolusAudioProcessor::getProgramName(int index)
{
    return juce::String("Sequencer step ") + juce::String(index + 1);
}

void AeolusAudioProcessor::changeProgramName(int /* index */, const juce::String& /* newName */)
{
}

//==============================================================================
void AeolusAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    _engine.prepareToPlay((float)sampleRate, samplesPerBlock);
    _blockCountWhenPrepared = _blockCount;
    _prepared = true;
}

void AeolusAudioProcessor::releaseResources()
{
    // When playback stops, you can use this as an opportunity to free up any
    // spare memory, etc.
    _prepared = false;
}

void AeolusAudioProcessor::continueOnMainThread(double milliseconds)
{
    _engine.continueReverbIR(milliseconds);
    aeolus::EngineGlobal::getInstance()->continueUpdatingStops(milliseconds);
}

void AeolusAudioProcessor::finishOnMainThread()
{
    _engine.continueReverbIR(std::numeric_limits<double>::max());
    aeolus::EngineGlobal::getInstance()->updateStops(aeolus::SAMPLE_RATE_F);
}

bool AeolusAudioProcessor::needsMainThread() const noexcept
{
    return _engine.needsReverbIR() || aeolus::EngineGlobal::getInstanceWithoutCreating()->arePipesRequested();
}

#ifndef JucePlugin_PreferredChannelConfigurations

bool AeolusAudioProcessor::canAddBus(bool isInput) const
{
#if AEOLUS_MULTIBUS_OUTPUT
    return !isInput;
#else
    ignoreUnused(isInput);
    return false;
#endif
}

bool AeolusAudioProcessor::canRemoveBus(bool isInput) const
{
#if AEOLUS_MULTIBUS_OUTPUT
    const auto nOutputs = getBusCount(false);
    return !isInput && nOutputs > 1;
#else
    ignoreUnused(isInput);
    return false;
#endif
}

bool AeolusAudioProcessor::canApplyBusCountChange(bool isInput, bool isAdding, BusProperties& outProperties)
{
#if AEOLUS_MULTIBUS_OUTPUT
    if (isInput)
        return false;

    if (getBusCount(false) == 0)
        return false;

    if (isAdding && !canAddBus(isInput))
        return false;

    if (!isAdding && !canRemoveBus(isInput))
        return false;

    if (isAdding) {
        outProperties.busName = String("Output/") + String(getBusCount(false));
        outProperties.defaultLayout = AudioChannelSet::mono();
        outProperties.isActivatedByDefault = true;
    }

    return true;
#else
    ignoreUnused(isInput, isAdding, outProperties);
    return false;
#endif
}

bool AeolusAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    static_assert(!JucePlugin_IsMidiEffect, "This plugin is not a MIDI effect");
    static_assert(JucePlugin_IsSynth, "This plugin is a synthesizer");

    // No inputs are expected.
    if (layouts.inputBuses.size() > 0)
        return false;

#if AEOLUS_MULTIBUS_OUTPUT

    for (int i = 0; i < layouts.outputBuses.size(); ++i) {
        auto channelSet = layouts.outputBuses.getUnchecked(i);

        // In multibus configuration all the output channels are mono
        if (channelSet != AudioChannelSet::mono())
            return false;
    }

    return true;
#else
    if (layouts.outputBuses.size() == 1 && layouts.outputBuses.getUnchecked(0) == AudioChannelSet::stereo())
        return true;

    return false;
#endif
}

void AeolusAudioProcessor::processorLayoutsChanged()
{
}

#endif // JucePlugin_PreferredChannelConfigurations

void AeolusAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    using namespace std::chrono;

    if (buffer.getNumSamples() == 0) {
        processMidi(midiMessages);
        return;
    }

    auto timestampStart = high_resolution_clock::now();

    juce::ScopedNoDenormals noDenormals;
    auto totalNumInputChannels  = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();

    // In case we have more outputs than inputs, this code clears any output
    // channels that didn't contain input data, (because these aren't
    // guaranteed to be empty - they may contain garbage).
    // This is here to avoid people getting screaming feedback
    // when they first compile a plugin, but obviously you don't need to keep
    // this code if your algorithm always overwrites all the output channels.
    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear(i, 0, buffer.getNumSamples());

    processMidi(midiMessages);

#if AEOLUS_MULTIBUS_OUTPUT

    _engine.setVolume(_parameters.volume->get());
    _engine.process(buffer, isNonRealtime());

#else

    float* outL = buffer.getWritePointer(0);
    float* outR = outL;

    if (totalNumOutputChannels > 1)
        outR = buffer.getWritePointer(1);

    _engine.setReverbWet(_parameters.reverbWet->get());
    _engine.setVolume(_parameters.volume->get());
    _engine.enableLimiter(_parameters.limiterEnabled->get());
    _engine.process(outL, outR, buffer.getNumSamples(), isNonRealtime());

    // Many voices reach it. Hosts may play silence from 100 (+40 dBFS) up.
    const float limit{ std::nextafter(100.0f, 0.0f) };
    FloatVectorOperations::clip(outL, outL, -limit, limit, buffer.getNumSamples());
    FloatVectorOperations::clip(outR, outR, -limit, limit, buffer.getNumSamples());

#endif // AEOLUS_MULTIBUS_OUTPUT

    ++_blockCount;

    auto timestampStop = high_resolution_clock::now();
    auto duration_us = duration_cast<microseconds> (timestampStop - timestampStart).count();

    float realTime_us = 1e6f * (float) buffer.getNumSamples() / _engine.getSampleRate();
    float load = duration_us / realTime_us;

    _processLoad = jmin(1.0f, 0.99f * _processLoad + 0.01f * load);

    if (_panicRequest) {
        _engine.allNotesOff();
        _panicRequest = false;
    }
}

void AeolusAudioProcessor::processMidi(juce::MidiBuffer& midiMessages)
{
    if (midiMessages.getNumEvents() == 0)
        return;

    for (auto msgIter : midiMessages) {
        const auto msg = msgIter.getMessage();

        // Handle clobal CCs
        const int ch = msg.getChannel();

        const int mask{ _engine.getMIDIControlChannelsMask() };

        if (aeolus::midi::matchChannelToMask(mask, ch) && msg.isController()) {
            int cc = msg.getControllerNumber();
            const float value = float(msg.getControllerValue()) / 127.0f;

            switch (cc) {
            case aeolus::CC_VOLUME:
                (*_parameters.volume) = value;
                break;
            case aeolus::CC_REVERB:
                (*_parameters.reverbWet) = value;
                break;
            case aeolus::CC_ALL_SOUND_OFF:
            case aeolus::CC_ALL_NOTES_OFF:
                panic();
                break;
            default:
                break;
            }
        }

        _engine.processMIDIMessage(msg);
    }
}

//==============================================================================
bool AeolusAudioProcessor::hasEditor() const
{
    return true; // (change this to false if you choose to not supply an editor)
}

juce::AudioProcessorEditor* AeolusAudioProcessor::createEditor()
{
#if AEOLUS_NO_EDITOR
    return nullptr;
#else
    auto* editor{ new AeolusAudioProcessorEditor (*this) };

    // Use native title bar for a stand-alone window
    if (wrapperType == wrapperType_Standalone) {
        if (TopLevelWindow::getNumTopLevelWindows() == 1) {
            if (TopLevelWindow* topWindow = TopLevelWindow::getTopLevelWindow(0)) {
                if (auto* w { dynamic_cast<DocumentWindow*>(topWindow) }) {
                    w->setTitleBarButtonsRequired(DocumentWindow::allButtons, false);
                }

            }
        }
    }

    return editor;
#endif
}

//==============================================================================
void AeolusAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = _engine.getPersistentState();

    if (auto* obj = state.getDynamicObject()) {
        obj->setProperty("parameters", _parameters.toVar());

        // Also in the global settings, which not every host keeps
        const auto* g = aeolus::EngineGlobal::getInstance();
        obj->setProperty("tuning_frequency", g->getTuningFrequency());
        obj->setProperty("tuning_scale", (int)g->getScale().getType());
        obj->setProperty("ui_scaling", g->getUIScalingFactor());
    }

    MemoryOutputStream stream(destData, false);

    JSON::writeToStream(stream, state);
}

/// The JSON parser calls itself for each level, a damaged state could overflow the stack.
static bool isNestedTooDeep(const void* data, int size)
{
    int depth{ 0 };

    for (int i = 0; i < size; ++i) {
        const char c{ static_cast<const char*>(data)[i] };

        if (c == '[' || c == '{') {
            if (++depth > 64)
                return true;
        } else if (c == ']' || c == '}') {
            --depth;
        }
    }

    return false;
}

void AeolusAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (isNestedTooDeep(data, sizeInBytes))
        return;

    MemoryInputStream stream(data, sizeInBytes, false);

    const auto state = JSON::parse(stream);

    if (const auto* obj = state.getDynamicObject()) {
        _parameters.fromVar(obj->getProperty("parameters"));

        auto* g = aeolus::EngineGlobal::getInstance();

        if (obj->hasProperty("tuning_frequency"))
            g->restoreTuning((float)obj->getProperty("tuning_frequency"), (int)obj->getProperty("tuning_scale"));

        if (const float scaling{ (float)obj->getProperty("ui_scaling") };
            scaling >= aeolus::UI_SCALING_MIN && scaling <= aeolus::UI_SCALING_MAX && scaling != g->getUIScalingFactor())
            g->setUIScalingFactor(scaling);
    }

    _engine.setPersistentState(state);

    if (!_prepared)
        return; // prepareToPlay() does the rest

    // A render may start at once and not wait for the main thread. While audio runs, that would take too long.
    if (_blockCount == _blockCountWhenPrepared)
        finishOnMainThread();

    // Makes the wrapper ask the host for the main thread now, and not only after the next block.
    if (needsMainThread())
        updateHostDisplay(ChangeDetails{}.withParameterInfoChanged(true));
}

//==============================================================================

void AeolusAudioProcessor::handleNoteOn(juce::MidiKeyboardState* source, int midiChannel, int midiNoteNumber, float /* velocity */)
{
    ignoreUnused(source);

    if (MessageManager::getInstance()->isThisTheMessageThread()) {
        _engine.postNoteEvent(true, midiNoteNumber, midiChannel);
    } else {
        _engine.noteOn(midiNoteNumber, midiChannel);
    }
}

void AeolusAudioProcessor::handleNoteOff(juce::MidiKeyboardState* source, int midiChannel, int midiNoteNumber, float /* velocity */)
{
    ignoreUnused(source);

    if (MessageManager::getInstance()->isThisTheMessageThread()) {
        _engine.postNoteEvent(false, midiNoteNumber, midiChannel);
    } else {
        _engine.noteOff(midiNoteNumber, midiChannel);
    }
}

//==============================================================================

AudioProcessor::BusesProperties AeolusAudioProcessor::getBusesProperties()
{
    BusesProperties buses;

#if AEOLUS_MULTIBUS_OUTPUT
    for (int i = 0; i < aeolus::N_OUTPUT_CHANNELS; ++i)
        buses = buses.withOutput(String("Output/") + String(i), AudioChannelSet::mono(), true);
#else
    buses = buses.withOutput("Output", AudioChannelSet::stereo(), true);
#endif

    return buses;
}

//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AeolusAudioProcessor();
}
