#include "game_face/core/occlusion.h"

#include "game_face/core/blendshapes.h"

#include <algorithm>
#include <cmath>

namespace game_face {

namespace {

// Face mesh landmark outlines (MediaPipe's FACEMESH_*EYEBROW, *EYE and the
// outer lips), in order around the shape.
constexpr std::array<int, 10> kBrowRight{70, 63, 105, 66, 107, 55, 65, 52, 53, 46};
constexpr std::array<int, 10> kBrowLeft{300, 293, 334, 296, 336, 285, 295, 282, 283, 276};
constexpr std::array<int, 16> kEyeRight{33, 246, 161, 160, 159, 158, 157, 173, 133, 155, 154, 153, 145, 144, 163, 7};
constexpr std::array<int, 16> kEyeLeft{263, 466, 388, 387, 386, 385, 384, 398, 362, 382, 381, 380, 374, 373, 390, 249};
constexpr std::array<int, 20> kLips{61, 185, 40, 39, 37, 0, 267, 269, 270, 409, 291, 375, 321, 405, 314, 17, 84, 181, 91, 146};

const std::array<FaceRegionShape, kFaceRegionCount> kShapes{{
    {kBrowRight, 1.2, 2.4, 0},
    {kBrowLeft, 1.2, 2.4, 0},
    {kEyeRight, 1.4, 2.4, 1.05},
    {kEyeLeft, 1.4, 2.4, 1.05},
    {kLips, 1.25, 1.6, 0},
}};

constexpr std::array<std::string_view, kFaceRegionCount> kNames{"brow.right", "brow.left", "eye.right", "eye.left",
                                                                "mouth"};

bool startsWith(std::string_view s, std::string_view prefix)
{
    return s.substr(0, prefix.size()) == prefix;
}

bool endsWith(std::string_view s, std::string_view suffix)
{
    return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
}

std::size_t index(FaceRegion r)
{
    return static_cast<std::size_t>(r);
}

} // namespace

std::string_view faceRegionName(FaceRegion region)
{
    return kNames[index(region)];
}

const FaceRegionShape& faceRegionShape(FaceRegion region)
{
    return kShapes[index(region)];
}

RegionFlags blendshapeRegions(std::size_t blendshape)
{
    RegionFlags out{};
    if (blendshape >= kBlendshapeNames.size())
        return out;
    const std::string_view name = kBlendshapeNames[blendshape];
    const bool left = endsWith(name, "Left");
    const bool right = endsWith(name, "Right");
    if (startsWith(name, "brow")) {
        out[index(FaceRegion::BrowLeft)] = !right;
        out[index(FaceRegion::BrowRight)] = !left;
    } else if (startsWith(name, "eye") || startsWith(name, "cheekSquint")) {
        out[index(FaceRegion::EyeLeft)] = left;
        out[index(FaceRegion::EyeRight)] = right;
    } else if (startsWith(name, "jaw") || startsWith(name, "mouth") || startsWith(name, "noseSneer")
               || name == "cheekPuff") {
        out[index(FaceRegion::Mouth)] = true;
    }
    return out;
}

void zeroCoveredBlendshapes(SignalValues& values, const RegionFlags& covered)
{
    if (std::none_of(covered.begin(), covered.end(), [](bool c) { return c; }))
        return;
    for (std::size_t i = 0; i < kBlendshapeNames.size(); ++i) {
        const RegionFlags regions = blendshapeRegions(i);
        for (std::size_t r = 0; r < kFaceRegionCount; ++r) {
            if (regions[r] && covered[r]) {
                values[i] = 0;
                break;
            }
        }
    }
}

bool OcclusionGate::wantsJudgement(const RegionValues& similarity, double time_ms, bool pending) const
{
    if (pending)
        return false;
    if (!last_judged_ms_)
        return true;
    const double since = time_ms - *last_judged_ms_;
    if (since < settings_.min_interval_ms)
        return false;
    if (since >= settings_.heartbeat_ms)
        return true;
    for (double s : similarity)
        if (!std::isnan(s) && s < settings_.trigger)
            return true;
    return false;
}

void OcclusionGate::applyJudgement(const RegionValues& scores)
{
    for (std::size_t r = 0; r < kFaceRegionCount; ++r) {
        const double v = scores[r];
        if (std::isnan(v))
            continue;
        if (!covered_[r] && v < settings_.enter[r])
            covered_[r] = true;
        else if (covered_[r] && v > settings_.leave[r])
            covered_[r] = false;
    }
}

void OcclusionGate::reset()
{
    last_judged_ms_.reset();
    covered_.fill(false);
}

} // namespace game_face
