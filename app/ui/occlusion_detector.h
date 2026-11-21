#pragma once

#include <game_face/core/face_tracker.h>
#include <game_face/core/occlusion.h>

#include <QImage>
#include <QPoint>
#include <QPointF>
#include <QString>

#include <array>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

// Which face regions are covered (game_face::OcclusionGate decides when to
// look; the selfie multiclass segmenter looks). Each frame costs well under a
// millisecond: the face is cropped to a small square and each region compared
// with how it looked when last judged. The segmenter (~70 ms) runs on a thread
// of its own when something changed, or once a second, so its verdict arrives
// a few frames later. Use from one thread.
class OcclusionDetector {
public:
    OcclusionDetector();
    ~OcclusionDetector();

    OcclusionDetector(const OcclusionDetector&) = delete;
    OcclusionDetector& operator=(const OcclusionDetector&) = delete;

    // Loads the segmenter. synchronous: judge inside update() instead of on
    // a thread (tests). Returns an error message, or an empty string.
    QString start(const std::filesystem::path& library_path, const std::filesystem::path& model_path,
                  bool synchronous = false);
    bool started() const { return started_; }

    // A frame with a face: the RGB888 image and its landmarks. Returns the
    // covered regions, including any verdict that arrived since last time.
    const game_face::RegionFlags& update(const QImage& image, const std::vector<game_face::Landmark>& landmarks,
                                         double time_ms);
    // The face was lost: forget it (everything visible until judged again).
    void reset();

    const game_face::RegionFlags& covered() const { return gate_.covered(); }
    int judgements() const { return judgements_; }

private:
    static constexpr int kSize = 320;  // the face crop's side, pixels

    struct View {
        QImage image;  // kSize x kSize RGB888
        QImage half;   // image at half size, for comparisons
        std::vector<QPointF> points;
        std::array<std::vector<QPoint>, game_face::kFaceRegionCount> pixels;
    };
    struct Job {
        QImage image;
        std::array<std::vector<QPoint>, game_face::kFaceRegionCount> pixels;
        int generation;
    };

    static std::optional<View> makeView(const QImage& image, const std::vector<game_face::Landmark>& landmarks);
    void collect();
    void run();  // the segmenter's thread

    game_face::OcclusionGate gate_;
    std::optional<View> judged_;  // the frame last sent for judgement
    bool started_ = false;
    bool synchronous_ = false;
    int judgements_ = 0;
    int generation_ = 0;  // bumped by reset(), so stale verdicts are dropped
    bool pending_ = false;

    struct Segmentation;
    std::unique_ptr<Segmentation> segmentation_;  // the segmenter, on its thread or here
    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<Job> job_;
    std::optional<std::pair<game_face::RegionValues, int>> verdict_;
    bool quit_ = false;
};
