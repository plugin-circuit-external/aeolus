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

#include "aeolus/engine.h"

using namespace juce;

AEOLUS_NAMESPACE_BEGIN

//==============================================================================

namespace settings {
const static char* tuningFrequency = "tuningFrequency";
const static char* tuningTemperament = "tuningTemperament";
const static char* mtsEnabled = "mtsEnabled";
const static char* uiScalingFactor = "uiScalingFactor";
}

EngineGlobal::EngineGlobal()
    : _rankwaves{}
    , _scale(Scale::EqualTemp)
    , _tuningFrequency(TUNING_FREQUENCY_DEFAULT)
    , _globalProperties{}
    , _mtsClient{ nullptr }
{
    _mtsClient = MTS_RegisterClient();

    PropertiesFile::Options options{};

    options.applicationName = ProjectInfo::projectName;
    options.filenameSuffix = ".settings";
    //options.osxLibrarySubFolder = "~/Library/Application Support";
    options.osxLibrarySubFolder = "Application Support";
    options.storageFormat = PropertiesFile::storeAsXML;

    _globalProperties.setStorageParameters(options);

    loadSettings();

    loadRankwaves();
    loadIRs();

    if (_mtsClient != nullptr)
        startTimer(100);
}

EngineGlobal::~EngineGlobal()
{
    if (_mtsClient != nullptr)
        MTS_DeregisterClient(_mtsClient);

    saveSettings();
    clearSingletonInstance();
}

void EngineGlobal::registerProcessorProxy(ProcessorProxy* proxy)
{
    jassert(proxy != nullptr);
    _processors.addIfNotAlreadyThere(proxy);
}

void EngineGlobal::unregisterProcessorProxy(ProcessorProxy* proxy)
{
    jassert(proxy != nullptr);
    _processors.removeAllInstancesOf(proxy);
}

void EngineGlobal::addListener(Listener* listener)
{
    jassert(listener != nullptr);
    _listeners.add(listener);
}

void EngineGlobal::removeListener(Listener* listener)
{
    jassert(listener != nullptr);
    _listeners.remove(listener);
}

void EngineGlobal::loadSettings()
{
    if (auto* propertiesFile = _globalProperties.getUserSettings()) {
        const float tuningFreq = (float)propertiesFile->getDoubleValue(settings::tuningFrequency, TUNING_FREQUENCY_DEFAULT);

        if (tuningFreq >= TUNING_FREQUENCY_MIN && tuningFreq <= TUNING_FREQUENCY_MAX)
            _tuningFrequency = tuningFreq;

        const int scaleType = propertiesFile->getIntValue(settings::tuningTemperament, (int)Scale::EqualTemp);

        if (scaleType >= (int)Scale::First && scaleType < (int)Scale::Total)
            _scale.setType(static_cast<Scale::Type>(scaleType));

        setMTSEnabled(propertiesFile->getBoolValue(settings::mtsEnabled, false));

        const float uiScalingFactor = (float)propertiesFile->getDoubleValue(settings::uiScalingFactor, UI_SCALING_DEFAULT);
        if (uiScalingFactor >= UI_SCALING_MIN && uiScalingFactor <= UI_SCALING_MAX)
            _uiScalingFactor = uiScalingFactor;
    }
}

void EngineGlobal::saveSettings()
{
    if (auto* propertiesFile = _globalProperties.getUserSettings()) {
        propertiesFile->setValue(settings::tuningFrequency, _tuningFrequency);
        propertiesFile->setValue(settings::tuningTemperament, (int)_scale.getType());
        propertiesFile->setValue(settings::mtsEnabled, _mtsEnabled);
        propertiesFile->setValue(settings::uiScalingFactor, _uiScalingFactor);
    }

    _globalProperties.saveIfNeeded();
}

StringArray EngineGlobal::getAllStopNames() const
{
    StringArray names;

    for (const auto* const rankwave : _rankwaves)
        names.add(rankwave->getStopName());

    return names;
}

Rankwave* EngineGlobal::getStopByName(const String& name)
{
    if (!_rankwavesByName.contains(name))
        return nullptr;

    return _rankwavesByName[name];
}

void EngineGlobal::updateStops(float sampleRate)
{
    _sampleRate = sampleRate;

    while (stepPipes() == Step::Worked) {}
}

bool EngineGlobal::continueUpdatingStops(double milliseconds)
{
    const double end{ Time::getMillisecondCounterHiRes() + milliseconds };

    do {
        const auto step{ stepPipes() };

        if (step != Step::Worked)
            return step == Step::Waiting;
    } while (Time::getMillisecondCounterHiRes() < end);

    return true;
}

Pipewave* EngineGlobal::findPipeToBuild(bool ofNextSet, bool& someInUse)
{
    for (int wanted = 2; wanted > 0; --wanted) {
        for (auto* rw : _rankwaves) {
            if (rw->getWanted() == wanted) {
                if (auto* pipe = rw->getPipeToBuild(ofNextSet, someInUse))
                    return pipe;
            }
        }
    }

    return nullptr;
}

EngineGlobal::Step EngineGlobal::stepPipes()
{
    if (_generator.isRunning()) {
        _generator.step();
        return Step::Worked;
    }

    // Reset first: what is requested from now on is found in the next round.
    if (!_pipesRequested.exchange(false))
        return Step::Finished;

    bool someInUse{ false };

    if (auto* pipe = findPipeToBuild(_retuning, someInUse)) {
        _pipesRequested = true;
        _generator.start(*pipe, _sampleRate);
        return Step::Worked;
    }

    if (someInUse) {
        // Voices of an earlier tuning end with the next block.
        _pipesRequested = true;
        return Step::Waiting;
    }

    if (_retuning) {
        _retuning = false;

        for (auto* rw : _rankwaves)
            rw->switchToNextSet();
    }

    return Step::Finished;
}

bool EngineGlobal::isConnectedToMTSMaster()
{
    if (_mtsClient != nullptr)
        return MTS_HasMaster(_mtsClient);

    return false;
}

String EngineGlobal::getMTSScaleName()
{
    if (_mtsClient == nullptr)
        return {};

    return String(MTS_GetScaleName(_mtsClient));
}

float EngineGlobal::getMTSNoteToFrequency(int midiNote, int midiChannel)
{
    if (_mtsClient == nullptr || !isConnectedToMTSMaster())
    {
        return _scale.getFrequencyForMidoNote(midiNote);
    }

    return (float)MTS_NoteToFrequency(_mtsClient, (char)midiNote, (char)midiChannel);
}

bool EngineGlobal::shouldMTSFilterNote(int midiNote, int midiChannel)
{
    if (_mtsClient == nullptr || !isConnectedToMTSMaster())
        return false;

    return MTS_ShouldFilterNote(_mtsClient, (char)midiNote, (char)midiChannel);
}

void EngineGlobal::setMTSEnabled(bool shouldBeEnabled)
{
    _mtsEnabled = shouldBeEnabled;

    if (_mtsEnabled && _mtsClient == nullptr) {
        _mtsClient = MTS_RegisterClient();
    } else if (!_mtsEnabled && _mtsClient != nullptr) {
        MTS_DeregisterClient(_mtsClient);
        _mtsClient = nullptr;
    }
}

void EngineGlobal::setUIScalingFactor(float f)
{
    _uiScalingFactor = jlimit(UI_SCALING_MIN, UI_SCALING_MAX, f);
    _listeners.call([&](Listener& listener){ listener.onUIScalingFactorChanged(_uiScalingFactor); });
}

void EngineGlobal::rebuildRankwaves()
{
    _generator.cancel();

    // Prepare all the rankwaves to be retuned
    for (auto* rw : _rankwaves) {
        rw->retunePipes(_scale, _tuningFrequency);
    }

    // @note We don't kill active voices - they will be using pipes from a parallel set.
    //       However, switching tuning very fast (while keeping the voice sustained)
    //       may result in voice to be killed.

    //       The new set takes over when it is complete.

    _retuning = true;
    requestPipes();
}

void EngineGlobal::restoreTuning(float frequency, int scaleType)
{
    if (!(frequency >= TUNING_FREQUENCY_MIN && frequency <= TUNING_FREQUENCY_MAX)
        || scaleType < (int)Scale::First || scaleType >= (int)Scale::Total)
        return;

    if (_tuningFrequency == frequency && (int)_scale.getType() == scaleType)
        return;

    _tuningFrequency = frequency;
    _scale.setType(static_cast<Scale::Type>(scaleType));
    rebuildRankwaves();
}

void EngineGlobal::loadRankwaves()
{
    auto& model = *Model::getInstance();

    for (int i = 0; i < model.getStopsCount(); ++i) {
        auto* synth = model[i];
        jassert(synth);

        auto rankwave = std::make_unique<Rankwave>(*synth);
        rankwave->createPipes(_scale, _tuningFrequency);

        auto* ptr = rankwave.get();
        _rankwaves.add(rankwave.release());
        _rankwavesByName.set(ptr->getStopName(), ptr);
    }
}

void EngineGlobal::loadIRs()
{
    _irs.clear();

    // Here we offset the IRs predelay for non-zero convolution instead.
    constexpr bool zeroDelay{ true };

    _irs.push_back({
        "York Guildhall Council Chamber",
        BinaryData::york_council_chamber_wav,
        BinaryData::york_council_chamber_wavSize,
        0.25f,
        zeroDelay,
        zeroDelay ? 0 : 216,
        {}
    });

    _irs.push_back({
        "St Laurentius, Molenbeek",
        BinaryData::st_laurentius_molenbeek_wav,
        BinaryData::st_laurentius_molenbeek_wavSize,
        0.8f,
        zeroDelay,
        zeroDelay ? 0 : 15,
        {}
    });

    _irs.push_back({
        "St Andrew's Church",
        BinaryData::st_andrews_church_wav,
        BinaryData::st_andrews_church_wavSize,
        1.0f,
        zeroDelay,
        zeroDelay ? 0 : 1796,
        {}
    });

    _irs.push_back({
        "St George's Episcopal Church",
        BinaryData::st_georges_far_wav,
        BinaryData::st_georges_far_wavSize,
        1.0f,
        zeroDelay,
        zeroDelay ? 0 : 1776,
        {}
    });

    _irs.push_back({
        "Lady Chapel, St Albans Cathedral",
        BinaryData::lady_chapel_stalbans_wav,
        BinaryData::lady_chapel_stalbans_wavSize,
        1.0f,
        zeroDelay,
        zeroDelay ? 0 : 385,
        {}
    });

    _irs.push_back({
        "1st Baptist Church, Nashville",
        BinaryData::_1st_baptist_nashville_balcony_wav,
        BinaryData::_1st_baptist_nashville_balcony_wavSize,
        1.0f,
        zeroDelay,
        zeroDelay ? 0 : 1764,
        {}
    });

    _irs.push_back({
        "Elveden Hall, Suffolk",
        BinaryData::elveden_hall_suffolk_england_wav,
        BinaryData::elveden_hall_suffolk_england_wavSize,
        0.1f,
        false,  // This one is delayed on purpose
        0,      // 28
        {}
    });

    _irs.push_back({
        "R1 Nuclear Reactor Hall",
        BinaryData::r1_nuclear_reactor_hall_wav,
        BinaryData::r1_nuclear_reactor_hall_wavSize,
        0.4f,
        zeroDelay,
        zeroDelay ? 0 : 1995,
        {}
    });

    _irs.push_back({
        "Sports Centre, University of York",
        BinaryData::york_uni_sportscentre_wav,
        BinaryData::york_uni_sportscentre_wavSize,
        0.4f,
        zeroDelay,
        zeroDelay ? 0 : 1309,
        {}
    });

    _irs.push_back({
        "York Minster",
        BinaryData::york_minster_wav,
        BinaryData::york_minster_wavSize,
        0.3f,
        zeroDelay,
        zeroDelay ? 0 : 3098,
        {}
    });

    AudioFormatManager manager;
    manager.registerBasicFormats();

    // A minimum size we can have is a single convolution block.
    _longestIRLength = dsp::Convolver::BlockSize;

    for (auto& ir : _irs) {
        // An editor of its own only needs the names
        if (ir.size == 0)
            continue;

        std::unique_ptr<InputStream> stream = std::make_unique<MemoryInputStream>(ir.data, ir.size, false);
        std::unique_ptr<AudioFormatReader> reader{manager.createReaderFor(std::move(stream))};
        ir.waveform.setSize(reader->numChannels, (int)reader->lengthInSamples);
        const auto offset{ (juce::int64)ir.startOffset };
        reader->read(&ir.waveform, 0, (int)(ir.waveform.getNumSamples() - offset), offset, true, true);

        ir.waveform.applyGain(ir.gain);

        _longestIRLength = jmax(_longestIRLength, ir.waveform.getNumSamples());
    }

}

bool EngineGlobal::updateMTSTuningCache()
{
    bool changed{};

    for (int midiNote = 0; midiNote < _mtsTuningCache.size(); ++midiNote) {
        const float f{ getMTSNoteToFrequency(midiNote) };
        if (_mtsTuningCache[midiNote] != f) {
            _mtsTuningCache[midiNote] = f;
            changed = true;
        }
    }

  return changed;
}

void EngineGlobal::timerCallback()
{
    if (!_mtsEnabled) return;

    auto changed{ updateMTSTuningCache() };

    if (changed) {
        rebuildRankwaves();
    }
}


JUCE_IMPLEMENT_SINGLETON(EngineGlobal)

//==============================================================================

Engine::Engine()
    : _sampleRate{SAMPLE_RATE_F}
    , _voicePool(*this)
    , _params{NUM_PARAMS}
    , _divisions{}
    , _sequencer{}
    , _subFrameBuffer{N_OUTPUT_CHANNELS, SUB_FRAME_LENGTH}
    , _divisionFrameBuffer{N_OUTPUT_CHANNELS, SUB_FRAME_LENGTH}
    , _voiceFrameBuffer{N_VOICE_CHANNELS, SUB_FRAME_LENGTH}
    , _remainedSamples{0}
    , _tremulantBuffer{1, SUB_FRAME_LENGTH}
    , _tremulantPhase{0.0f}
    , _convolver{}
    , _selectedIR{0}
    , _reverbTailCounter{0}
    , _interpolator{1.0f, N_OUTPUT_CHANNELS}
    , _midiKeyboardState{}
    , _volumeLevel{}
    , _midiControlChannelsMask{ (1 << 16) - 1 }
    , _midiSwellChannelsMask{ (1 << 16) - 1 }
{
    populateDivisions();

    // Sequencer can be created only after the divisions have been populated.
    _sequencer = std::make_unique<Sequencer>(*this, SEQUENCER_N_STEPS);
}

Engine::~Engine()
{
    delete _nextConvolver.load();
    delete _oldConvolver.load();
}

void Engine::prepareToPlay(float sampleRate, int frameSize)
{
    ignoreUnused(frameSize);

    // Voices of an earlier tuning would keep their pipes from being generated.
    for (auto* division : _divisions)
        division->reset();

    // Make sure the stops wavetable is updated.
    auto* g = EngineGlobal::getInstance();
    g->updateStops(SAMPLE_RATE_F);

    _limiterSpec.threshold = 0.8f;
    _limiterSpec.attack = 1000.0f / sampleRate;
    _limiterSpec.release = 1.0f / sampleRate;
    _limiterSpec.sustain = std::max(0, int(sampleRate * 0.5f));

    // Audio doesn't run now, so the reverb can be replaced at once.
    delete _oldConvolver.exchange(nullptr);
    takeNextConvolver();
    delete _oldConvolver.exchange(nullptr);
    _convolverInPreparation.reset();
    _irInPreparation = -1;

    if (const int num{ _selectedIR }; _loadedIR != num) {
        _convolver = createConvolver(num);
        _convolver->setIR(g->getIRs()[num].waveform);
        _loadedIR = num;
    }

    _convolver->setDryWet(1.0f, 0.25f, true);

    _interpolator.setRatio(SAMPLE_RATE_F / sampleRate); // 44100 / sampleRate
    _sampleRate = sampleRate;

    reset();
}

void Engine::reset()
{
    NoteEvent event;
    while (_pendingNoteEvents.receive(event)) {}

    for (auto& key : _heldKeys)
        key = 0;

    for (auto* division : _divisions)
        division->reset();

    for (auto& state : _limiterState)
        dsp::Limiter::resetState(_limiterSpec, state);

    _stopControlMode.reset();
    _interpolator.reset();
    _remainedSamples = 0;
    _tremulantPhase = 0.0f;

    if (_convolver != nullptr) {
        _convolver->reset();
        _reverbTailCounter = _convolver->length();
    }
}

static int getConvolverLength(const EngineGlobal::IR& ir)
{
    return int(ir.waveform.getNumSamples() / dsp::Convolver::BlockSize + 1) * dsp::Convolver::BlockSize;
}

std::unique_ptr<dsp::Convolver> Engine::createConvolver(int num) const
{
    const auto& ir = EngineGlobal::getInstance()->getIRs()[num];

    auto convolver = std::make_unique<dsp::Convolver>();
    convolver->setLength(getConvolverLength(ir));
    convolver->prepareToPlay(SAMPLE_RATE_F, SUB_FRAME_LENGTH); // these parameters are irrelevant
    convolver->setZeroDelay(ir.zeroDelay);
    return convolver;
}

void Engine::postReverbIR(int num)
{
    // The change will happen later, but the UI shows it already.
    if (isPositiveAndBelow(num, EngineGlobal::getInstance()->getIRs().size()))
        _selectedIR = num;
}

void Engine::continueReverbIR(double milliseconds)
{
    delete _oldConvolver.exchange(nullptr);

    const int num{ _selectedIR };

    // Another one was chosen before the audio thread took the last one: it isn't wanted any more.
    if (_loadedIR >= 0 && _loadedIR != num) {
        if (const std::unique_ptr<dsp::Convolver> unwanted{ _nextConvolver.exchange(nullptr) })
            _loadedIR = std::numeric_limits<int>::max();
    }

    // Before the first prepareToPlay() there is nothing to replace.
    if (_loadedIR < 0 || _loadedIR == num) {
        _convolverInPreparation.reset();
        _irInPreparation = -1;
        return;
    }

    const double end{ Time::getMillisecondCounterHiRes() + milliseconds };

    if (_irInPreparation != num) {
        _convolverInPreparation = createConvolver(num);
        _convolverInPreparation->beginIR(EngineGlobal::getInstance()->getIRs()[num].waveform);
        _irInPreparation = num;
    }

    while (!_convolverInPreparation->continueIR()) {
        if (Time::getMillisecondCounterHiRes() >= end)
            return;
    }

    _irInPreparation = -1;
    _loadedIR = num;
    _nextConvolver = _convolverInPreparation.release();
}

void Engine::takeNextConvolver()
{
    // The last one must have been deleted, the audio thread can't do it.
    if (_nextConvolver.load() == nullptr || _oldConvolver.load() != nullptr)
        return;

    std::unique_ptr<dsp::Convolver> next{ _nextConvolver.exchange(nullptr) };

    // The main thread can take it back.
    if (next == nullptr)
        return;

    next->copyDryWet(*_convolver);
    _convolver.swap(next);
    _reverbTailCounter = _convolver->length();
    _oldConvolver = next.release();
}

float Engine::getReverbLengthInSeconds() const
{
    return float(getConvolverLength(EngineGlobal::getInstance()->getIRs()[_selectedIR])) * SAMPLE_RATE_R;
}

void Engine::setReverbWet(float v)
{
    _convolver->setDryWet(1.0f, v);
}

void Engine::setVolume(float v)
{
    _params[VOLUME].setValue(v);
}

void Engine::enableLimiter(bool shouldBeEnabled)
{
    _limiterEnabled = shouldBeEnabled;
}

bool Engine::isLimiterEnabled() const
{
    return _limiterEnabled;
}

void Engine::process(float* outL, float* outR, int numFrames, bool isNonRealtime)
{
    jassert(outL != nullptr);
    jassert(outR != nullptr);

    float* origOutL = outL;
    float* origOutR = outR;
    int origNumFrames = numFrames;

    takeNextConvolver();
    processPendingNoteEvents();

    bool wasAudioGenerated = false;

    while (numFrames > 0)
    {
        if (_remainedSamples > 0)
        {
            const int idx = SUB_FRAME_LENGTH - _remainedSamples;
            const float* subL = _subFrameBuffer.getReadPointer(0, idx);
            const float* subR = _subFrameBuffer.getReadPointer(1, idx);

            while (_remainedSamples > 0 && _interpolator.canWrite()) {
                _interpolator.write(*subL, *subR);
                --_remainedSamples;
                subL += 1;
                subR += 1;
            }

            while (numFrames > 0 && _interpolator.canRead()) {
                _interpolator.read(*outL, *outR);
                numFrames -= 1;
                outL += 1;
                outR += 1;
            }
        }

        if (_remainedSamples == 0 && numFrames > 0)
        {
            wasAudioGenerated |= processSubFrame();
            jassert(_remainedSamples > 0);
        }
    }

    // When there is no audio generated we let the reverb tail to
    // sound and stop the reverb processing to avoid convolving with silence.
    if (wasAudioGenerated)
        _reverbTailCounter = _convolver->length();
    else
        _reverbTailCounter = jmax(0, _reverbTailCounter - origNumFrames);

    if (_reverbTailCounter > 0 && _convolver->isAudible()) {
        _convolver->setNonRealtime(isNonRealtime);
        _convolver->process(origOutL, origOutR, origOutL, origOutR, origNumFrames);
    }

    applyVolume(origOutL, origOutR, origNumFrames);

    // Apply limiter
    if (_limiterEnabled) {
        dsp::Limiter::process(_limiterSpec, _limiterState[0], origOutL, origOutL, origNumFrames);
        dsp::Limiter::process(_limiterSpec, _limiterState[1], origOutR, origOutR, origNumFrames);
    }

    _volumeLevel.left.process(origOutL, origNumFrames);
    _volumeLevel.right.process(origOutR, origNumFrames);
}

void Engine::process(AudioBuffer<float>& out, bool isNonRealtime)
{
    ignoreUnused(isNonRealtime);

    const int numChannels = out.getNumChannels();
    int numFrames = out.getNumSamples();

    takeNextConvolver();
    processPendingNoteEvents();

    bool wasAudioGenerated = false;

    int outIdx = 0;

    while (numFrames > 0) {
        int idx = SUB_FRAME_LENGTH - _remainedSamples;

        while (_remainedSamples > 0 && _interpolator.canWrite()) {
            for (int ch = 0; ch < numChannels; ++ch)
                _interpolator.writeUnchecked(_subFrameBuffer.getReadPointer(ch)[idx], (size_t) ch);

            _interpolator.writeIncrement();

            _remainedSamples -= 1;
            idx += 1;
        }

        while (numFrames > 0 && _interpolator.canRead()) {
            for (int ch = 0; ch < numChannels; ++ch)
                out.getWritePointer(ch)[outIdx] = _interpolator.readUnchecked(ch);

            _interpolator.readIncrement();

            numFrames -= 1;
            outIdx += 1;
        }

        if (_remainedSamples == 0 && numFrames > 0)
        {
            wasAudioGenerated |= processSubFrame();
            jassert(_remainedSamples > 0);
        }

    }

    // Multibus processing does not have a convolver FX

    // Global volume across all the buses
    applyVolume(out);

    _volumeLevel.left.process(out);
    _volumeLevel.right = _volumeLevel.left;
}

void Engine::processMIDIMessage(const MidiMessage& message)
{
    // Process global CCs
    if (midi::matchChannelToMask(getMIDIControlChannelsMask(), message.getChannel())) {
        processControlMIDIMessage(message);
    }

    if (message.isController()) {
        // Process divisions CCs
        for (auto* division : _divisions)
            division->handleControlMessage(message);
    } else if (message.isNoteOnOrOff()) {
        // Notes on/off. A note off only counts if the key was held on its channel.
        const int note{ message.getNoteNumber() };
        const int channelBit{ 1 << (message.getChannel() - 1) };
        const int held{ _heldKeys[note].load(std::memory_order_relaxed) };

        if (message.isNoteOn()) {
            _heldKeys[note].store(uint16_t(held | channelBit), std::memory_order_relaxed);
            noteOn(note, message.getChannel());
        } else if ((held & channelBit) != 0) {
            _heldKeys[note].store(uint16_t(held & ~channelBit), std::memory_order_relaxed);
            noteOff(note, message.getChannel());
        }
    }
}

void Engine::noteOn(int note, int midiChannel)
{
    clearDivisionsTriggerFlag();

    bool handled{ false };

    // Handle key switches
    // @note If a key switch falls within the playable range we need to make
    //       sure we don't process corresponding note-on event, otherwise
    //       navigating the sequencer will create a spurious sounds.
    if (midi::matchChannelToMask(getMIDIControlChannelsMask(), midiChannel)) {
        if (isKeySwitchBackward(note)) {
            _sequencer->stepBackward();
            handled = true;
        } else if (isKeySwitchForward(note)) {
            _sequencer->stepForward();
            handled = true;
        }
    }

    // Handle keys
    if (!handled) {

        // Ignore note-on event if filtered by MTS.
        auto* g = aeolus::EngineGlobal::getInstance();

        if (!g->shouldMTSFilterNote(note, midiChannel)) {
            for (auto* division : _divisions)
                division->noteOn(note, midiChannel);
        }
    }
}

void Engine::noteOff(int note, int midiChannel)
{
    clearDivisionsTriggerFlag();

    for (auto* division : _divisions) {
        division->noteOff(note, midiChannel);
    }
}

void Engine::allNotesOff()
{
    for (auto* division : _divisions)
        division->allNotesOff();

    for (auto& key : _heldKeys)
        key.store(0, std::memory_order_relaxed);
}

Range<int> Engine::getMidiKeyboardRange() const
{
    int minNote = -1;
    int maxNote = -1;

    for (auto* division : _divisions) {
        int min, max;
        division->getAvailableRange(min, max);

        if (min >= 0 && max >= 0) {
            if (minNote < 0 || minNote > min)
                minNote = min;

            if (maxNote < 0 || maxNote < max)
                maxNote = max;
        }
    }

    return Range<int>(minNote, maxNote);
}

std::set<int> Engine::getKeySwitches() const
{
    std::set<int> keySwitches{};

    for (int key : _sequencerStepBackwardKeySwitches)
        keySwitches.insert(key);

    for (int key : _sequencerStepForwardKeySwitches)
        keySwitches.insert(key);

    return keySwitches;
}

Division* Engine::getDivisionByName(const String& name)
{
    for (auto* division : _divisions) {
        if (division->getName() == name)
            return division;
    }

    return nullptr;
}

var Engine::getPersistentState() const
{
    auto* obj = new DynamicObject();

    // Save control channel
    obj->setProperty("midi_ctrl_channels_mask", getMIDIControlChannelsMask());
    obj->setProperty("midi_swell_channels_mask", getMIDISwellChannelsMask());

    // Save the IR.
    int irNum = _selectedIR;
    obj->setProperty("ir", irNum);

    // Save divisions.
    Array<var> divisions;

    for (auto* division : _divisions)
        divisions.add(division->getPersistentState());

    obj->setProperty("divisions", divisions);

    obj->setProperty("sequencer", _sequencer->getPersistentState());

    return var{obj};
}

void Engine::setPersistentState(const var& state)
{
    if (const auto* obj = state.getDynamicObject()) {
        // Restore control channels

        if (const auto& v = obj->getProperty("midi_ctrl_channel"); !v.isVoid()) {
            int ch = (int)v;
            if (ch == 0)
                setMIDIControlChannelsMask((1 << 16) - 1);
            else
                setMIDIControlChannelsMask(midi::channelToMask(jlimit(1, 16, ch)));
        } else {
            setMIDIControlChannelsMask(obj->getProperty("midi_ctrl_channels_mask"));
        }

        if (const auto& v = obj->getProperty("midi_swell_channel"); !v.isVoid()) {
            int ch = (int)v;
            if (ch == 0)
                setMIDISwellChannelsMask((1 << 16) - 1);
            else
                setMIDISwellChannelsMask(midi::channelToMask(jlimit(1, 16, ch)));
        } else {
            setMIDISwellChannelsMask(obj->getProperty("midi_swell_channels_mask"));
        }

        // Restore the IR
        postReverbIR(obj->getProperty("ir"));

        // Restore the sequencer
        _sequencer->setPersistentState(obj->getProperty("sequencer"));

        // Restore the divisions after the sequencer (in case we are restoring
        // from a state that did not have a sequencer before).
        if (const auto* divisions = obj->getProperty("divisions").getArray()) {

            if (divisions->size() != _divisions.size()) {
                DBG("Saved state is invalid and will be ignored");
                return;
            }

            for (int divIdx = 0; divIdx < _divisions.size(); ++divIdx) {
                auto* division = _divisions.getUnchecked(divIdx);
                division->setPersistentState(divisions->getReference(divIdx));
            }
        }

    }
}

void Engine::populateDivisions()
{
    const auto configFile = getCustomOrganConfigFile();

    if (configFile.exists()) {
        FileInputStream stream(configFile);
        loadDivisionsFromConfig(stream);
    } else {
        MemoryInputStream stream(BinaryData::default_organ_json, BinaryData::default_organ_jsonSize, false);
        loadDivisionsFromConfig(stream);
    }

    // Remove all the links if any.
    for (auto* division : _divisions) {
        division->clearLinkedDivisions();
    }


    // Update division links after they've been loaded.
    for (auto* division : _divisions) {
        division->populateLinkedDivisions();
    }

    // @todo Do we want the divisions to be reordered by the couplings?
}

// @internal Helper to populate key switches from a single number or a list
static void populateKeySwitchesVector(std::vector<int>& switches, const var& v)
{
    if (v.isVoid())
        return;

    switches.clear();

    if (v.isInt()) {
        switches.push_back((int)v);
    } else if (v.isArray()) {
        if (auto* a = v.getArray()) {
            for (const auto& key : *a)
                switches.push_back((int)key);
        }
    }
}

void Engine::loadDivisionsFromConfig(InputStream& stream)
{
    // Load organ config JSON
    auto config = JSON::parse(stream);

    if (auto* divisions = config.getProperty("divisions", {}).getArray()) {
        for (int i = 0; i < divisions->size(); ++i) {
            if (auto* divisionObj = divisions->getUnchecked(i).getDynamicObject()) {
                auto division = std::make_unique<Division>(*this);

                division->initFromVar(divisions->getUnchecked(i));

                _divisions.add(division.release());
            }
        }
    }

    if (auto* sequencer = config.getProperty("sequencer", {}).getDynamicObject()) {
        if (var v = sequencer->getProperty("backward_key"); !v.isVoid())
            populateKeySwitchesVector(_sequencerStepBackwardKeySwitches, v);

        if (var v = sequencer->getProperty("forward_key"); !v.isVoid())
            populateKeySwitchesVector(_sequencerStepForwardKeySwitches, v);
    }
}

void Engine::clearDivisionsTriggerFlag()
{
    for (auto* division : _divisions)
        division->clearTriggerFlag();
}

void Engine::postNoteEvent(bool onOff, int note, int midiChannel)
{
    _pendingNoteEvents.send({onOff, note, midiChannel});
}

bool Engine::processSubFrame()
{
    jassert(_subFrameBuffer.getNumChannels() == _divisionFrameBuffer.getNumChannels());
    jassert(_subFrameBuffer.getNumSamples() == _divisionFrameBuffer.getNumSamples());

    generateTremulant();

    _subFrameBuffer.clear();

    bool wasAudioGenerated = false;

    // From the pedal up: a division needs the keys of those that are linked to it. A step later
    // it would have released the notes that they had just started.
    for (int i = _divisions.size(); --i >= 0;)
        _divisions.getUnchecked(i)->updateAggregatedKeysState();

    for (auto* division : _divisions) {

        _divisionFrameBuffer.clear();

        const bool hasVoices = division->process(_divisionFrameBuffer, _voiceFrameBuffer);
        wasAudioGenerated |= hasVoices;

        if (hasVoices) {
            division->modulate(_divisionFrameBuffer, _tremulantBuffer);

            for (int ch = 0; ch < _subFrameBuffer.getNumChannels(); ++ch)
                _subFrameBuffer.addFrom(ch, 0, _divisionFrameBuffer, ch, 0, SUB_FRAME_LENGTH);
        }

#if AEOLUS_MULTIBUS_OUTPUT
        division->volumeLevel().left.process(_divisionFrameBuffer);
        division->volumeLevel().right = division->volumeLevel().left;
#else
        division->volumeLevel().left.process(_divisionFrameBuffer, 0);
        division->volumeLevel().right.process(_divisionFrameBuffer, 1);
#endif
    }

    _remainedSamples = SUB_FRAME_LENGTH;

    return wasAudioGenerated;
}

void Engine::processPendingNoteEvents()
{
    NoteEvent event;

    while (_pendingNoteEvents.receive(event)) {
        if (event.on)
            noteOn(event.note, event.midiChannel);
        else
            noteOff(event.note, event.midiChannel);
    }
}

void Engine::generateTremulant()
{
    float* buf = _tremulantBuffer.getWritePointer(0);
    jassert(buf != nullptr);

    for (int i = 0; i < SUB_FRAME_LENGTH; ++i) {
        const float s = sinf(_tremulantPhase);
        buf[i] = s * TREMULANT_LEVEL;
        _tremulantPhase += TREMULANT_PHASE_INCREMENT;

        if (_tremulantPhase >= juce::MathConstants<float>::twoPi)
            _tremulantPhase -= juce::MathConstants<float>::twoPi;
    }
}

void Engine::applyVolume(AudioBuffer<float>& out)
{
    if (_params[VOLUME].isSmoothing()) {
        for (int i = 0; i < out.getNumSamples(); ++i) {
            const float g = _params[VOLUME].nextValue() * VOLUME_GAIN;

            for (int ch = 0; ch < out.getNumChannels(); ++ch)
                out.getWritePointer(ch)[i] *= g;
        }
    } else {
        const float g = _params[VOLUME].target() * VOLUME_GAIN;
        out.applyGain(g);
    }
}

void Engine::applyVolume(float* outL, float* outR, int numFrames)
{
    if (_params[VOLUME].isSmoothing()) {
        for (int i = 0; i < numFrames; ++i) {
            const float g = _params[VOLUME].nextValue() * VOLUME_GAIN;
            outL[i] *= g;
            outR[i] *= g;
        }
    } else {
        const float g = _params[VOLUME].target() * VOLUME_GAIN;

        for (int i = 0; i < numFrames; ++i) {
            outL[i] *= g;
            outR[i] *= g;
        }
    }
}

void Engine::processControlMIDIMessage(const MidiMessage& message)
{
    // @note VST3 will not pass the program change MIDI messages through.
    //       Instead program change must be handled at the processor level
    //       via the setCurrentProgram() method.

    // Here we handle the program change message nevertheless
    // in case of a non-VST3 or stand-alone plugin.
    if (message.isProgramChange()) {
        int step = message.getProgramChangeNumber();

        if (step >= 0 && step < _sequencer->getStepsCount())
            _sequencer->setStep(step);
    } else if (message.isController() && message.getControllerNumber() == CC_STOP_BUTTONS) {
        const auto value{ message.getControllerValue() };

        if ((value & 0xC8) == 0x40) {
            // 01mm0ggg
            StopControlMode mode { StopControlMode::Disabled };

            const int modeValue{ (value >> 4) & 0x03 };
            switch (modeValue) {
                case 0: mode = StopControlMode::Disabled; break;
                case 1: mode = StopControlMode::SetOff; break;
                case 2: mode = StopControlMode::SetOn; break;
                case 3: mode = StopControlMode::Toggle; break;
                default: break;
            }

            _stopControlMode = mode;
            _stopControlGroup = value & 0x07;

            if (_stopControlMode == StopControlMode::Disabled) {
                // Disable message does not require a 2nd part and can be processed immeditely.
                processStopControlMessage();

                _stopControlMode.reset();
            }
        } else if ((value & 0xE0) == 0) {
            // 000bbbbb
            if (_stopControlMode.has_value()) {
                _stopControlButton = value & 0x1F;

                processStopControlMessage();
            }
        } else {
            _stopControlMode.reset();
        }
    }
}

void Engine::processStopControlMessage()
{
    if (!_stopControlMode.has_value())
        return;

    if (!juce::isPositiveAndBelow(_stopControlGroup, _divisions.size()))
        return;

    auto* division{ _divisions.getUnchecked(_stopControlGroup) };

    const auto mode{ *_stopControlMode };

    // A division has fewer stops than the message has numbers.
    if (mode != StopControlMode::Disabled && !juce::isPositiveAndBelow(_stopControlButton, division->getStopsCount()))
        return;

    switch (mode) {
        case StopControlMode::Disabled:
            division->disableAllStops();
            break;
        case StopControlMode::SetOff:
            division->enableStop(_stopControlButton, false);
            break;
        case StopControlMode::SetOn:
            division->enableStop(_stopControlButton, true);
            break;
        case StopControlMode::Toggle:
            division->enableStop(_stopControlButton, !division->isStopEnabled(_stopControlButton));
            break;
        default:
            break;
    }
}

void Engine::perform(Command command, int index)
{
    if (onCommand)
        onCommand(command, index, false);

    auto cancelStops = [](Division& division) {
        for (int i = 0; i < division.getStopsCount(); ++i)
            division.getStopByIndex(i).setEnabled(false);
    };

    switch (command) {
        case Command::RecallStep:
            if (isPositiveAndBelow(index, _sequencer->getStepsCount()))
                _sequencer->setStep(index, false); // Do not capture current state
            break;
        case Command::CaptureStep:
            if (isPositiveAndBelow(index, _sequencer->getStepsCount()))
                _sequencer->captureStateToStep(index);
            break;
        case Command::StepBackward:
            _sequencer->stepBackward();
            break;
        case Command::StepForward:
            _sequencer->stepForward();
            break;
        case Command::CancelStops:
            if (isPositiveAndBelow(index, _divisions.size()))
                cancelStops(*_divisions[index]);
            break;
        case Command::CancelAll:
            for (auto* division : _divisions) {
                cancelStops(*division);
                division->cancelAllLinks();
                division->setTremulantEnabled(false);
            }
            break;
    }

    if (onCommand)
        onCommand(command, index, true);
}

bool Engine::isKeySwitchForward(int key) const
{
    return std::find(_sequencerStepForwardKeySwitches.begin(),
                     _sequencerStepForwardKeySwitches.end(),
                     key) != _sequencerStepForwardKeySwitches.end();
}

bool Engine::isKeySwitchBackward(int key) const
{
    return std::find(_sequencerStepBackwardKeySwitches.begin(),
                     _sequencerStepBackwardKeySwitches.end(),
                     key) != _sequencerStepBackwardKeySwitches.end();
}

AEOLUS_NAMESPACE_END
