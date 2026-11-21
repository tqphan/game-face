#include "gate.h"

#include <cmath>

namespace occlusion {

void OcclusionGate::reset()
{
    judged_.reset();
    covered_.fill(false);
    judgements_ = 0;
}

void OcclusionGate::update(const WorkFrame& frame, std::int64_t time_ms)
{
    judged_now_ = false;
    const QImage small = halfSize(frame.image);
    bool changed = !judged_;
    similarity_.fill(kNoScore);
    if (judged_) {
        for (int r = 0; r < kRegionCount; ++r) {
            const double s = regionSimilarity(*judged_, judged_small_, frame, small, r);
            similarity_[static_cast<std::size_t>(r)] = s;
            if (!std::isnan(s) && s < settings_.trigger)
                changed = true;
        }
    }
    const std::int64_t since = time_ms - judged_ms_;
    const bool due = !judged_ || since >= settings_.heartbeat_ms;
    if (!(changed || due) || (judged_ && since < settings_.min_interval_ms))
        return;

    const Scores s = seg_->score(frame);
    judged_now_ = true;
    ++judgements_;
    judged_ = frame;
    judged_small_ = small;
    judged_ms_ = time_ms;
    for (int r = 0; r < kRegionCount; ++r) {
        const double v = s[static_cast<std::size_t>(r)];
        if (std::isnan(v))
            continue;
        seg_scores_[static_cast<std::size_t>(r)] = v;
        bool& c = covered_[static_cast<std::size_t>(r)];
        if (!c && v < settings_.enter[static_cast<std::size_t>(r)])
            c = true;
        else if (c && v > settings_.leave[static_cast<std::size_t>(r)])
            c = false;
    }
}

} // namespace occlusion
