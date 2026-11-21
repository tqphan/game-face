#include "clips.h"

#include <QElapsedTimer>

#include <algorithm>
#include <cstdio>
#include <map>

namespace occlusion {

namespace {

struct Tally {
    int segments = 0;          // covered region-segments
    int detected = 0;          // ... marked covered for most of the segment's second half
    std::vector<int> onset;    // frames until first marked covered
    std::vector<int> release;  // frames until marked visible again once uncovered
    int never_released = 0;
    long visible_frames = 0;   // visible region-frames
    long false_frames = 0;     // ... marked covered
};

int medianOf(std::vector<int> v)
{
    if (v.empty())
        return -1;
    std::ranges::sort(v);
    return v[v.size() / 2];
}

} // namespace

int runClips(Lab& lab, const QString& dataset, const GateSettings& settings, int fpi)
{
    QString error;
    const auto samples = loadDataset(dataset, &error);
    std::map<QString, std::map<QString, Sample>> by;
    for (const auto& s : samples)
        by[s.person][s.name] = s;

    std::vector<std::pair<QString, QStringList>> clips;
    for (const char* c : {"beanie", "bangs", "hand_mouth", "mask", "sunglasses", "hand_eye", "mug", "scarf_cap",
                          "hair_eye", "hand_brows", "finger_brow", "headset", "pen", "fingers_lips", "chin_fist",
                          "phone_eye", "strands", "straw", "glasses"})
        clips.push_back({c, {"clean", c, "clean"}});
    clips.push_back({"expressions", {"clean", "smile", "clean", "surprised", "clean", "eyes_closed", "clean"}});
    clips.push_back({"turned+dim", {"clean", "turned", "clean", "dim", "clean"}});

    OcclusionGate gate(lab.seg.get(), settings);
    std::map<QString, Tally> tallies;
    std::int64_t clock = 0;
    long frames = 0, lost = 0, judgements = 0;
    double gate_ms = 0, quiet_ms = 0;
    long quiet_frames = 0;
    std::vector<double> wobble_covered, wobble_visible;

    for (const auto& [person, names] : by) {
        for (const auto& [clip, sequence] : clips) {
            if (!std::ranges::all_of(sequence, [&](const QString& n) { return names.contains(n); }))
                continue;
            Tally& t = tallies[clip];
            gate.reset();
            std::uint32_t seed = 777;
            std::array<bool, kRegionCount> was_covered{};
            for (const QString& name : sequence) {
                const Sample& s = names.at(name);
                const QImage image = QImage(s.path).convertToFormat(QImage::Format_RGB888);
                std::array<int, kRegionCount> onset, release, late_covered;
                onset.fill(-1);
                release.fill(-1);
                late_covered.fill(0);
                std::map<std::string, std::pair<float, float>> range;  // per blendshape, after settling
                for (int f = 0; f < fpi; ++f) {
                    const QImage frame = cameraFrame(image, seed);
                    clock += 33;
                    ++frames;
                    auto face = lab.video_tracker->detect(
                        {frame.constBits(), frame.width(), frame.height(), static_cast<int>(frame.bytesPerLine())}, clock);
                    if (!face || !face->face_found) {
                        ++lost;
                        continue;
                    }
                    if (f >= 5) {
                        for (const auto& b : face->blendshapes) {
                            auto [it, fresh] = range.try_emplace(b.name, b.score, b.score);
                            it->second.first = std::min(it->second.first, b.score);
                            it->second.second = std::max(it->second.second, b.score);
                        }
                    }
                    auto wf = makeWorkFrame(frame, *face);
                    if (!wf)
                        continue;
                    QElapsedTimer timer;
                    timer.start();
                    gate.update(*wf, clock);
                    const double ms = double(timer.nsecsElapsed()) / 1e6;
                    gate_ms += ms;
                    if (gate.judgedThisFrame()) {
                        ++judgements;
                    } else {
                        quiet_ms += ms;
                        ++quiet_frames;
                    }
                    for (int r = 0; r < kRegionCount; ++r) {
                        const auto i = static_cast<std::size_t>(r);
                        if (s.unsure[i])
                            continue;
                        const bool c = gate.covered()[i];
                        if (s.covered[i]) {
                            if (c && onset[i] < 0)
                                onset[i] = f;
                            if (c && f >= fpi / 2)
                                ++late_covered[i];
                        } else {
                            ++t.visible_frames;
                            t.false_frames += c;
                            if (was_covered[i] && !c && release[i] < 0)
                                release[i] = f;
                        }
                    }
                }
                // Wobble: the largest range of the region's blendshapes over
                // the segment (a free signal: the tracker's own output).
                std::array<double, kRegionCount> wobble{};
                for (const auto& [name, mm] : range)
                    for (int r : blendshapeRegions(name))
                        wobble[static_cast<std::size_t>(r)] =
                            std::max(wobble[static_cast<std::size_t>(r)], double(mm.second - mm.first));
                for (int r = 0; r < kRegionCount; ++r) {
                    const auto i = static_cast<std::size_t>(r);
                    if (s.unsure[i])
                        continue;
                    (s.covered[i] ? wobble_covered : wobble_visible).push_back(wobble[i]);
                    if (s.covered[i]) {
                        ++t.segments;
                        if (late_covered[i] * 2 >= fpi - fpi / 2)
                            ++t.detected;
                        if (onset[i] >= 0)
                            t.onset.push_back(onset[i]);
                    } else if (was_covered[i]) {
                        if (release[i] >= 0)
                            t.release.push_back(release[i]);
                        else
                            ++t.never_released;
                    }
                }
                for (int r = 0; r < kRegionCount; ++r)
                    was_covered[static_cast<std::size_t>(r)] = s.covered[static_cast<std::size_t>(r)];
            }
        }
        std::printf("%s done\n", qPrintable(person));
        std::fflush(stdout);
    }

    std::printf("\n%-13s %-17s %-14s %-14s %s\n", "clip", "covered caught", "onset (median)", "release", "visible marked covered");
    Tally all;
    for (const auto& [clip, sequence] : clips) {
        if (!tallies.contains(clip))
            continue;
        const Tally& t = tallies[clip];
        all.segments += t.segments;
        all.detected += t.detected;
        all.onset.insert(all.onset.end(), t.onset.begin(), t.onset.end());
        all.release.insert(all.release.end(), t.release.begin(), t.release.end());
        all.never_released += t.never_released;
        all.visible_frames += t.visible_frames;
        all.false_frames += t.false_frames;
        const int on = medianOf(t.onset), rel = medianOf(t.release);
        std::printf("%-13s %5d / %-9d %6s         %6s%-8s %5.1f%%\n", qPrintable(clip), t.detected, t.segments,
                    on < 0 ? "-" : qPrintable(QStringLiteral("%1 ms").arg(on * 33)),
                    rel < 0 ? "-" : qPrintable(QStringLiteral("%1 ms").arg(rel * 33)),
                    t.never_released ? qPrintable(QStringLiteral(" (%1 stuck)").arg(t.never_released)) : "",
                    t.visible_frames ? 100.0 * double(t.false_frames) / double(t.visible_frames) : 0.0);
    }
    std::printf("%-13s %5d / %-9d %6d ms      %6d ms (%d stuck)  %5.1f%%\n", "all", all.detected, all.segments,
                medianOf(all.onset) * 33, medianOf(all.release) * 33, all.never_released,
                all.visible_frames ? 100.0 * double(all.false_frames) / double(all.visible_frames) : 0.0);
    const double seconds = double(frames) / 30.0;
    std::printf("\n%ld frames (%.0f s at 30 fps), face lost in %ld\n", frames, seconds, lost);
    std::printf("segmenter runs: %ld (%.2f per second)\n", judgements, double(judgements) / seconds);
    double wins = 0;
    for (double c : wobble_covered)
        for (double v : wobble_visible)
            wins += c > v ? 1.0 : (c == v ? 0.5 : 0.0);
    std::sort(wobble_covered.begin(), wobble_covered.end());
    std::sort(wobble_visible.begin(), wobble_visible.end());
    if (!wobble_covered.empty() && !wobble_visible.empty())
        std::printf("blendshape wobble over a segment: covered median %.3f, visible median %.3f, AUC %.2f\n",
                    wobble_covered[wobble_covered.size() / 2], wobble_visible[wobble_visible.size() / 2],
                    wins / (double(wobble_covered.size()) * double(wobble_visible.size())));
    std::printf("gate cost per frame: %.2f ms on average, %.2f ms without a segmenter run\n",
                frames ? gate_ms / double(frames - lost) : 0.0, quiet_frames ? quiet_ms / double(quiet_frames) : 0.0);
    return 0;
}

} // namespace occlusion
