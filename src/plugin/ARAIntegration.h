#pragma once

#include <JuceHeader.h>
#include "OfflineAnalysis.h"

#if JucePlugin_Enable_ARA
// Copies the first selected playback region's analysis into playback time.
// Call on the model/message thread.
bool get_ara_selection_analysis(juce::ARAEditorView* view, clip_analysis& analysis, float& start);
#endif
