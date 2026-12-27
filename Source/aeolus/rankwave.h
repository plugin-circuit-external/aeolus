// ----------------------------------------------------------------------------
//
//  Copyright (C) 2021 Arthur Benilov <arthur.benilov@gmail.com>
//  Copyright (C) 2003-2013 Fons Adriaensen <fons@linuxaudio.org>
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

#include "aeolus/globals.h"
#include "aeolus/addsynth.h"
#include "aeolus/scale.h"

#include <vector>

AEOLUS_NAMESPACE_BEGIN

/**
 * @brief Single pipe wavetable.
 *
 * This class represents a single pipe mapped to a model (additive synth),
 * note, and frequency.
 */
class Pipewave final
{
public:

    /// Envelope state.
    enum EnvState
    {
        Idle,
        Attack,
        Release,
        Over
    };

    /// Playback state.
    struct State
    {
        Pipewave *pipewave = nullptr;
        EnvState env = Idle;
        float* playPtr = nullptr;               // _p_p
        float playInterpolation = 0.0;          // _y_p
        float playInterpolationSpeed = 0.0f;    // _z_p
        float* releasePtr = nullptr;            // _p_r
        float releaseInterpolation = 0.0f;      // _y_r
        float releaseGain = 0.0f;               // _g_r
        int releaseCount = 0;                   // _i_r

        float gain = 1.0f;
        float chiffGain = 0.0f;

        /// Tells the pipe that its wavetable is not read any more.
        void leave() { if (pipewave != nullptr) --pipewave->_users; }
        void release() { if (pipewave != nullptr) pipewave->release(*this); }
        bool isTriggered() const noexcept { return pipewave != nullptr && env == Attack; }
        bool isIdle() const noexcept { return env == Idle; }
        bool isOver() const noexcept { return env == Over; }
        void reset() { pipewave = nullptr; env = Idle;}
    };

    Pipewave() = delete;
    Pipewave(Addsynth& model, int note, float freq);
    Pipewave(Pipewave& other);
    ~Pipewave();

    const Addsynth& getModel() const noexcept { return _model; }

    // After changing the frequency of the pipe, the wavetable must be regenerated
    // by calling prepareToPlay() method.
    void setFrequency(float f) noexcept { _freq = f; }
    void setNeedsToBeRebuilt(bool v) noexcept { _needsToBeRebuilt = v; }
    bool doesNeedToBeRebuilt() const noexcept { return _needsToBeRebuilt.load(); }

    int getNote() const noexcept { return _note + _model.getNoteMin(); }
    float getFreqency() const noexcept { return _freq; }
    float getPipeFrequency() const noexcept;

    /// Whether a voice may still read the wavetable.
    bool isInUse() const noexcept { return _users.load() > 0; }

    /**
     * Generates the wavetable of a pipe in small steps, on the main thread.
     */
    class Generator
    {
    public:
        void start(Pipewave& pipe, float sampleRate);
        bool isRunning() const noexcept { return _pipe != nullptr; }
        /// Adds one harmonic, or finishes the wavetable after the last one.
        void step();
        void cancel() noexcept { _pipe = nullptr; }

    private:
        friend class Pipewave;

        Pipewave* _pipe{ nullptr };
        juce::Random _random;
        std::vector<float> _arg, _att;
        float _f1{};
        float _v0{};
        int _harmonic{};
    };

    /// The state has to be left again, see State::leave().
    State trigger();
    void release(Pipewave::State& state);

    void play(State& state, float* out, juce::Random& rnd);

private:
    void beginGenwave(Generator& generator, float sampleRate);
    bool continueGenwave(Generator& generator); // Returns true when finished

    static void looplen(float f, float sampleRate, int lmax, int& aa, int& bb);
    static void attgain(float* att, int n, float p);

    Addsynth& _model;
    int _note;
    float _freq;
    float _sampleRate;

    // Tells whether this pipewave needs to be re-generated.
    // This is required for example when changing the tuninig.
    std::atomic<bool> _needsToBeRebuilt;

    std::atomic<int> _users{ 0 };   // Voices that play this pipe

    int _attackLength;          // _l0
    int _loopLength;            // _l1
    int _sampleStep;            // _k_s
    int _releaseLength;         // _k_r
    float _releaseMultiplier;   // _m_r
    float _releaseDetune;       // _d_r
    float _instability;         // _d_p

    std::vector<float> _wavetable;

    float* _attackStartPtr; // _p0
    float* _loopStartPtr;   // _p1
    float* _loopEndPtr;     // _p2
};

//==============================================================================

/**
 * @brief Pipes across the keys range.
 *
 * This class is a collection of pipes based on the same
 * additive synth model.
 */
class Rankwave
{
public:
    Rankwave(Addsynth& model);

    void createPipes(const Scale& scale, float tuningFreq);

    // Recalculate pipes tuning based on the current global scale and A4 frequency,
    // or global MTS tuning if enabed.
    void retunePipes(const Scale& scale, float tuningFreq);

    juce::String getStopName() const { return _model.getStopName(); }
    bool isForNote(int note) const noexcept { return note >= _noteMin && note <= _noteMax; }
    int getNoteMin() const noexcept { return _noteMin; }
    int getNoteMax() const noexcept { return _noteMax; }

    /**
     * The wavetables are only generated for the stops that are used:
     * the whole organ would take seconds and more than 70 MB.
     */
    void want(bool drawn) noexcept;
    int getWanted() const noexcept { return _wanted.load(); }

    /// Whether the pipe can play. If not, it will be the next one to be generated.
    bool isReady(int note) noexcept;

    /**
     * Returns a pipe of the current or of the next set that still has to be generated, or nullptr.
     * Pipes that are still played are left out.
     */
    Pipewave* getPipeToBuild(bool ofNextSet, bool& someInUse);

    void switchToNextSet() noexcept { _pipeSetIndex = 1 - _pipeSetIndex.load(); }

    Pipewave::State trigger(int note);

private:
    Addsynth& _model;
    int _noteMin;
    int _noteMax;

    // Two sets of pipes to be able to switch between tunings
    // without releasing all the voices.
    std::array<juce::OwnedArray<Pipewave>, 2> _pipes;
    std::atomic<int> _pipeSetIndex{ 0 };

    std::atomic<int> _wanted{ 0 };  // 1: by a step of the sequencer, 2: drawn
    std::atomic<int> _asked{ -1 };  // Pipe of a key that is held
};

AEOLUS_NAMESPACE_END
