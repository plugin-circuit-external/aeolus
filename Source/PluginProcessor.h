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

#pragma once

#include <JuceHeader.h>

#include "aeolus/engine.h"

#include "Parameters.h"

//==============================================================================
/**
*/
class AeolusAudioProcessor : public juce::AudioProcessor,
                                    juce::MidiKeyboardState::Listener,
                                    aeolus::EngineGlobal::ProcessorProxy
{
public:
    //==============================================================================
    AeolusAudioProcessor();
    ~AeolusAudioProcessor() override;

    Parameters& getParametersContainer() noexcept { return _parameters; }

    void panic() noexcept { _panicRequest = true; }
    bool takePanicRequest() noexcept { return _panicRequest.exchange(false); }

    //==============================================================================
    // aeolus::EngineGlobal::ProcessorProxy
    juce::AudioProcessor* getAudioProcessor() override { return this; }
    aeolus::Engine& getEngine() override { return _engine; }
    void killAllVoices() override { panic(); }
    int getNumberOfActiveVoices() override { return _engine.getVoiceCount(); }

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override { _engine.reset(); }

    /// Work that the audio thread leaves to the main thread: generating pipes and reverbs. For about the given time.
    void continueOnMainThread(double milliseconds);
    bool needsMainThread() const noexcept;
    /// All of that work at once. Audio may run or start meanwhile.
    void finishOnMainThread();

   #ifndef JucePlugin_PreferredChannelConfigurations
    bool canAddBus(bool isInput) const override;
    bool canRemoveBus(bool isInput) const override;
    bool canApplyBusCountChange(bool isInput, bool isAdding, BusProperties& outProperties) override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processorLayoutsChanged() override;
#endif

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processMidi (juce::MidiBuffer& midiMessages);

    //==============================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    //==============================================================================
    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    //==============================================================================
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    //==============================================================================
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    float getProcessLoad() const noexcept { return _processLoad; }
    int getActiveVoiceCount() const noexcept { return (int) _engine.getVoiceCount(); }

    /// Counts the blocks.
    uint32_t getBlockCount() const noexcept { return _blockCount; }

    /// For an editor whose engine runs somewhere else.
    void showProcessLoad(float load) noexcept { _processLoad = load; }

    // juce::MidiKeyboardState::Listener
    void handleNoteOn(juce::MidiKeyboardState* source, int midiChannel, int midiNoteNumber, float velocity) override;
    void handleNoteOff(juce::MidiKeyboardState* source, int midiChannel, int midiNoteNumber, float velocity) override;

private:

    static BusesProperties getBusesProperties();

    aeolus::Engine _engine;

    Parameters _parameters;

    std::atomic<float> _processLoad;
    std::atomic<bool> _panicRequest;
    std::atomic<uint32_t> _blockCount{ 0 };
    bool _prepared{ false };
    uint32_t _blockCountWhenPrepared{ 0 };

    //==============================================================================
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AeolusAudioProcessor)
};
