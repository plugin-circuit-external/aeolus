// Replaces Source/aeolus/dsp/adsrenv.h and adsrenv.cpp, whose origin has no clear licence. The results are the same.

#pragma once

#include "aeolus/globals.h"

#include <cmath>

AEOLUS_NAMESPACE_BEGIN

namespace dsp {

/** Attack, decay, sustain, release. Every slope runs exponentially towards a level a little beyond its end, so that it gets there in time. */
class Envelope
{
public:
    enum State { Off, Attack, Decay, Sustain, Release };

    /// Times in seconds.
    struct Trigger
    {
        float attack  = 0.0f;
        float decay   = 0.0f;
        float sustain = 1.0f;
        float release = 1.0f;
    };

    State state() const noexcept { return _state; }
    float level() const noexcept { return _level; }

    void trigger(const Trigger& t, float sampleRate = SAMPLE_RATE_F)
    {
        _sustain = t.sustain;
        _attack.set(t.attack * sampleRate, AttackOvershoot, 1.0f + AttackOvershoot);
        _decay.set(t.decay * sampleRate, FallOvershoot, t.sustain - FallOvershoot);
        _release.set(t.release * sampleRate, FallOvershoot, -FallOvershoot);
        _level = 0.0f;
        _state = Attack;
    }

    void release()
    {
        if (_state != Off)
            _state = Release;
    }

    float next()
    {
        if (_state == Attack) {
            _level = _attack.next(_level);

            if (_level >= 1.0f) {
                _level = 1.0f;
                _state = Decay;
            }
        } else if (_state == Decay) {
            _level = _decay.next(_level);

            if (_level <= _sustain) {
                _level = _sustain;
                _state = _level > 0.0f ? Sustain : Off;
            }
        } else if (_state == Release) {
            _level = _release.next(_level);

            if (_level <= 0.0f) {
                _level = 0.0f;
                _state = Off;
            }
        }

        return _level;
    }

private:
    static constexpr float AttackOvershoot = 0.3f;
    static constexpr float FallOvershoot = 0.0001f;

    struct Slope
    {
        float factor = 0.0f, offset = 0.0f;

        void set(float samples, float overshoot, float target)
        {
            factor = samples <= 0.0f ? 0.0f : std::exp(-std::log((1.0f + overshoot) / overshoot) / samples);
            offset = target * (1.0f - factor);
        }

        float next(float level) const noexcept { return offset + level * factor; }
    };

    Slope _attack, _decay, _release;
    float _sustain = 0.0f, _level = 0.0f;
    State _state = Off;
};

} // namespace dsp

AEOLUS_NAMESPACE_END
