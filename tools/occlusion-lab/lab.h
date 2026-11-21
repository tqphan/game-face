#pragma once

#include "methods.h"
#include "segmenter.h"

#include <game_face/core/face_tracker.h>

#include <QString>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace occlusion {

// The face tracker, the segmenter and the methods.
struct Lab {
    std::unique_ptr<game_face::FaceTracker> tracker;        // image mode
    std::unique_ptr<game_face::FaceTracker> video_tracker;  // video mode, for simulated clips
    std::unique_ptr<Segmenter> segmenter;
    SkinColourMethod skin;
    std::unique_ptr<SegmenterMethod> seg;
    ReferenceMethod ref;
    std::unique_ptr<ConsistencyMethod> cons;

    std::vector<Method*> methods() { return {&skin, seg.get(), &ref, cons.get()}; }

    // Looks for libmediapipe and the models next to the program unless given.
    static std::unique_ptr<Lab> create(QString* error, const QString& library = {},
                                       const QString& face_model = {}, const QString& seg_model = {});

    std::optional<WorkFrame> track(const QImage& image, QString* error, game_face::FaceFrame* face = nullptr);
};

// A labelled image: <dataset>/<person>/<name>.(png|jpg), labelled in
// <dataset>/labels.json:
//   { "default": { "<name>": <label>, ... },
//     "<person>/<name>": <label> }        // overrides for one image
// where <label> is the covered regions, ["brow.left", ...], or
// {"covered": [...], "unsure": [...]}; unsure regions aren't scored.
// Each person's clean.* is their reference for the reference method.
struct Sample {
    QString person;
    QString name;
    QString path;
    std::array<bool, kRegionCount> covered{};
    std::array<bool, kRegionCount> unsure{};
};

std::vector<Sample> loadDataset(const QString& dir, QString* error);

struct ScoredSample {
    Sample sample;
    std::optional<WorkFrame> frame;
    std::vector<Scores> scores;      // per method
    std::vector<QImage> overlays;    // per method
    std::vector<double> ms;          // per method
};

struct BenchResult {
    std::vector<ScoredSample> samples;
    std::vector<QString> methods;
    std::vector<double> best_thresholds;  // per method
    QString report;
};

BenchResult runBench(Lab& lab, const std::vector<Sample>& samples,
                     const std::function<void(int done, int total)>& progress = {});

// Side by side: the photo with the labels, then each method's overlay with
// its verdicts at `thresholds`.
QImage annotate(const ScoredSample& s, const std::vector<QString>& methods, const std::vector<double>& thresholds);

} // namespace occlusion
