#pragma once

#include "gate.h"
#include "lab.h"

namespace occlusion {

// Plays simulated clips through the video-mode tracker and the occlusion
// gate: per person, sequences of dataset images (clean -> covered -> clean,
// clean -> expressions -> clean, ...), each held for `frames_per_image`
// frames of camera noise and sub-pixel motion at 30 fps. Reports, per
// covering, how often and how fast the gate marks the covered regions, how
// often it wrongly marks visible ones, and how often the segmenter ran.
int runClips(Lab& lab, const QString& dataset, const GateSettings& settings, int frames_per_image = 30);

} // namespace occlusion
