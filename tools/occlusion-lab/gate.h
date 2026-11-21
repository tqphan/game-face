#pragma once

// Decides per frame which regions are covered, running the (expensive)
// segmenter only when something may have changed: each frame, every region is
// compared with how it looked when the segmenter last judged it (cheap); the
// segmenter runs again when a region's appearance has changed, or as a
// heartbeat, never more often than min_interval_ms. A region turns covered
// when its segmenter score drops below `enter` and visible again above
// `leave`. A covered region's blendshapes should be zeroed.

#include "methods.h"

#include <array>
#include <cstdint>
#include <optional>

namespace occlusion {

struct GateSettings {
    double trigger = 0.6;  // appearance similarity below this: judge again
    // Per region (brow.right, brow.left, eye.right, eye.left, mouth): a
    // segmenter score below `enter` marks it covered, above `leave` visible
    // again. From the dataset: visible brows never scored below 0.76, eyes
    // 0.58, mouths 0.84; the mouth's is strict because a little coverage
    // already breaks its blendshapes.
    std::array<double, kRegionCount> enter{0.60, 0.60, 0.56, 0.56, 0.78};
    std::array<double, kRegionCount> leave{0.66, 0.66, 0.60, 0.60, 0.82};
    int heartbeat_ms = 1000;    // judge at least this often
    int min_interval_ms = 200;  // and at most this often
};

class OcclusionGate {
public:
    explicit OcclusionGate(SegmenterMethod* seg, GateSettings settings = {})
        : seg_(seg), settings_(settings) {}

    void update(const WorkFrame& frame, std::int64_t time_ms);
    void reset();

    const std::array<bool, kRegionCount>& covered() const { return covered_; }
    const Scores& similarity() const { return similarity_; }  // this frame vs the last judged one
    const Scores& segScores() const { return seg_scores_; }   // the last judgement
    bool judgedThisFrame() const { return judged_now_; }
    int judgements() const { return judgements_; }

private:
    SegmenterMethod* seg_;
    GateSettings settings_;
    std::optional<WorkFrame> judged_;
    QImage judged_small_;
    std::int64_t judged_ms_ = 0;
    std::array<bool, kRegionCount> covered_{};
    Scores similarity_{};
    Scores seg_scores_{};
    bool judged_now_ = false;
    int judgements_ = 0;
};

} // namespace occlusion
