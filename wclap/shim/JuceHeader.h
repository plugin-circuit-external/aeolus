// In place of the header that JUCE's CMake writes.
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "BinaryData.h"

#if ! AEOLUS_NO_EDITOR
 #include "no_responses.h"
#endif

using namespace juce;

namespace ProjectInfo
{
inline constexpr const char* projectName = JucePlugin_Name;
inline constexpr const char* companyName = JucePlugin_Manufacturer;
inline constexpr const char* versionString = JucePlugin_VersionString;
}
