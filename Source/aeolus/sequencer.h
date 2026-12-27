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

#include "aeolus/globals.h"
#include "aeolus/shared.h"
#include <atomic>
#include <vector>

AEOLUS_NAMESPACE_BEGIN

class Engine;

/**
 * A sequence of organ divisions states (including the stops and tremulant state).
 */
class Sequencer
{
public:

    struct DivisionState
    {
        std::vector<Shared<bool>> stops;    ///< Stops enablement mask.
        Shared<bool> tremulant;             ///< Tremulant enablement.

        std::vector<Shared<bool>> links;    ///< Manuals links.

        juce::var getPersistentState() const;
        void setPersistentState(const juce::var& v);
    };

    struct OrganState
    {
        std::vector<DivisionState> divisions;

        juce::var getPersistentState() const;
        void setPersistentState(const juce::var& v);
    };

    Sequencer() = delete;
    Sequencer(Engine& engine, int numSteps);

    Engine& getEngine() noexcept { return _engine; }

    int getStepsCount() const noexcept { return (int)_steps.size(); }
    int getCurrentStep() const noexcept { return _currentStep; }

    juce::var getPersistentState() const;
    void setPersistentState(const juce::var& v);

    /**
     * Capture the organ state from the engine into the current step.
     */
    void captureCurrentStep();

    void captureStateToStep(int index);

    void setStep(int index, bool captureCurrentState = true);

    void stepBackward();
    void stepForward();

    /// For the two halves of a split editor: the stored steps, and the current one without recalling it.
    OrganState& getStep(int index) { return _steps[index]; }
    void showCurrentStep(int index, bool dirty) noexcept { _currentStep = index; _dirty = dirty; }
    void wantPipes() const;

    void setCurrentStepDirty() noexcept { _dirty = true; }
    bool isCurrentStepDirty() const noexcept { return _dirty; }

private:

    void initFromEngine();
    void captureState(OrganState& organState);
    void recallState(const OrganState& organState);

    Engine& _engine;
    std::vector<OrganState> _steps;
    std::atomic<int> _currentStep;

    std::atomic<bool> _dirty;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Sequencer)
};

AEOLUS_NAMESPACE_END
