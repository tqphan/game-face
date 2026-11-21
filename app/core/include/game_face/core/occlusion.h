#pragma once

// Covered face regions (a hat over the brows, a hand over the mouth, ...).
// MediaPipe fills in covered landmarks with a guess, and the blendshapes read
// from them are then wrong; game-face sets them to 0 instead. Which regions
// are covered is decided by MediaPipe's selfie multiclass segmenter (how much
// of the region is "face skin"), run only when a region's appearance changed;
// see tools/occlusion-lab/README.md for how this was chosen and tuned.

#include "signals.h"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

namespace game_face {

// Left and right are the subject's, as in MediaPipe's landmark sets and
// blendshape names (browDownLeft is the subject's left brow).
enum class FaceRegion { BrowRight, BrowLeft, EyeRight, EyeLeft, Mouth };
inline constexpr std::size_t kFaceRegionCount = 5;

using RegionFlags = std::array<bool, kFaceRegionCount>;
using RegionValues = std::array<double, kFaceRegionCount>;

std::string_view faceRegionName(FaceRegion region);  // "brow.right", ...

// A region's area: the outline through these face mesh landmarks, scaled
// about its centroid by (scale_x, scale_y), minus the outline scaled by
// hole_scale when that's above 0 (the eye itself, for the eyes).
struct FaceRegionShape {
    std::span<const int> outline;
    double scale_x;
    double scale_y;
    double hole_scale;
};
const FaceRegionShape& faceRegionShape(FaceRegion region);

// The regions a blendshape (an index into kBlendshapeNames) is read from:
// brow*, eye* and cheekSquint* by side, browInnerUp from both brows, jaw*,
// mouth*, cheekPuff and noseSneer* from the mouth; none for _neutral.
RegionFlags blendshapeRegions(std::size_t blendshape);

// Sets every blendshape read from a covered region to 0.
void zeroCoveredBlendshapes(SignalValues& values, const RegionFlags& covered);

struct OcclusionGateSettings {
    // Appearance similarity (0..1) to the last judged frame below this:
    // judge again.
    double trigger = 0.6;
    // Segmenter face-skin score below `enter` marks a region covered, above
    // `leave` visible again. In occlusion-lab's dataset visible brows never
    // scored below 0.76, eyes 0.58 and mouths 0.84; the mouth's threshold is
    // strict because a little coverage already breaks its blendshapes.
    RegionValues enter{0.60, 0.60, 0.56, 0.56, 0.78};
    RegionValues leave{0.66, 0.66, 0.60, 0.60, 0.82};
    double heartbeat_ms = 1000;    // judge at least this often
    double min_interval_ms = 200;  // and at most this often
};

// When to run the segmenter, and the covered state from its scores. The
// caller compares each region with how it looked in the last frame sent for
// judgement and passes the similarities to wantsJudgement().
class OcclusionGate {
public:
    explicit OcclusionGate(OcclusionGateSettings settings = {}) : settings_(settings) {}

    // similarity: per region, NaN when unknown. pending: a judgement is
    // still running.
    bool wantsJudgement(const RegionValues& similarity, double time_ms, bool pending) const;
    // The frame at time_ms was sent for judgement.
    void judgementStarted(double time_ms) { last_judged_ms_ = time_ms; }
    // The segmenter's face-skin score per region (NaN: no verdict).
    void applyJudgement(const RegionValues& scores);

    const RegionFlags& covered() const { return covered_; }
    // Forgets everything (the face was lost): all regions visible.
    void reset();

private:
    OcclusionGateSettings settings_;
    std::optional<double> last_judged_ms_;
    RegionFlags covered_{};
};

} // namespace game_face
