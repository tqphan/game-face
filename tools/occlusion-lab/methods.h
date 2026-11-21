#pragma once

// Ways to tell whether each face region is covered, whatever covers it. Each
// method scores every region's visibility from 0 (covered) to 1 (clearly
// visible); a region is called covered when its score is below the method's
// threshold.

#include "regions.h"
#include "segmenter.h"

#include <game_face/core/face_tracker.h>

#include <QImage>
#include <QRectF>
#include <QString>

#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace occlusion {

inline constexpr int kWorkSize = 320;

// The face, cropped square around its landmarks and scaled to kWorkSize, so
// every method sees it at the same scale whatever the camera resolution.
struct WorkFrame {
    QImage image;                 // RGB888, kWorkSize x kWorkSize
    std::vector<QPointF> points;  // the 478 landmarks, in work pixels
    std::array<RegionMask, kRegionCount> regions;
    std::vector<QPoint> cheeks;
    QRectF crop;                  // the crop, in source image pixels
    std::map<std::string, float> blendshapes;  // from the full frame
    QImage source;                             // the full frame, RGB888
};

// A small change to a frame for the self-consistency check.
struct Perturbation {
    const char* name;
    double angle = 0;  // degrees, about the centre
    double shift = 0;  // fraction of the width, right and down
    double zoom = 0;   // fraction cropped from each side, then scaled back up
};
QImage perturb(const QImage& image, const Perturbation& p);

// One frame of a simulated clip of a still face: sensor noise (uniform +-4)
// and sub-pixel head motion (+-0.7 px, +-0.3 degrees). seed advances.
QImage cameraFrame(const QImage& image, std::uint32_t& seed);

// The image at half size (blurs away noise and small misalignment).
QImage halfSize(const QImage& image);

// How alike one region looks in two frames (0..1): the region is aligned by
// an affine fit of its landmarks, then compared by luminance correlation times
// chroma similarity. *_small are halfSize() of the frames' images. NaN if the
// region has too few pixels. overlay (optional): darkened where they differ.
double regionSimilarity(const struct WorkFrame& reference, const QImage& reference_small, const struct WorkFrame& frame,
                        const QImage& frame_small, int region, QImage* overlay = nullptr);

// Which region a blendshape belongs to (-1: none). Left/Right are the
// subject's, as for the regions; browInnerUp counts for both brows.
std::vector<int> blendshapeRegions(const std::string& name);

std::optional<WorkFrame> makeWorkFrame(const QImage& rgb, const game_face::FaceFrame& face);

using Scores = std::array<double, kRegionCount>;
inline constexpr double kNoScore = std::numeric_limits<double>::quiet_NaN();

class Method {
public:
    virtual ~Method() = default;
    virtual QString name() const = 0;
    virtual double defaultThreshold() const = 0;
    virtual Scores score(const WorkFrame& frame) = 0;
    // Per pixel "looks visible" (Grayscale8, work size) from the last score(),
    // for the lab's overlay. May be null.
    virtual QImage overlay() const { return {}; }
};

// Is the region still the colour of this person's cheeks? Skin colour stats
// (YCrCb median and spread) come from the cheeks in the same frame.
class SkinColourMethod : public Method {
public:
    QString name() const override { return QStringLiteral("skin"); }
    double defaultThreshold() const override { return 0.5; }
    Scores score(const WorkFrame& frame) override;
    QImage overlay() const override { return overlay_; }

private:
    QImage overlay_;
};

// How much of the region does the selfie multiclass segmenter call face skin
// (rather than hair, body skin such as a hand, clothes or accessories)?
class SegmenterMethod : public Method {
public:
    // zoom_mouth: also segment a close crop of the mouth from the full frame
    // (a second run) and score the mouth from that, for thin objects.
    explicit SegmenterMethod(Segmenter* segmenter, bool zoom_mouth = false)
        : segmenter_(segmenter), zoom_mouth_(zoom_mouth) {}
    QString name() const override { return zoom_mouth_ ? QStringLiteral("segz") : QStringLiteral("seg"); }
    double defaultThreshold() const override { return 0.5; }
    Scores score(const WorkFrame& frame) override;
    QImage overlay() const override { return overlay_; }
    const std::vector<QImage>& masks() const { return masks_; }
    QString lastError() const { return error_; }

private:
    Segmenter* segmenter_;
    bool zoom_mouth_;
    std::vector<QImage> masks_;
    QImage overlay_;
    QString error_;
};

// Does the region still look like it did in a reference capture of the same
// face with nothing covering it? Each region is aligned to the reference with
// an affine fit of its landmarks, then compared: luminance correlation (so
// lighting changes matter less) times chroma similarity.
class ReferenceMethod : public Method {
public:
    QString name() const override { return QStringLiteral("ref"); }
    double defaultThreshold() const override { return 0.35; }
    void setReference(const WorkFrame& frame);
    bool hasReference() const { return reference_.has_value(); }
    Scores score(const WorkFrame& frame) override;
    QImage overlay() const override { return overlay_; }

private:
    std::optional<WorkFrame> reference_;
    QImage reference_small_;
    QImage overlay_;
};

// Runs the landmarker again on perturbed copies of the face crop and scores
// each region by how far its blendshapes move from the full frame's values:
// a visible region is read from the pixels and stays put, a covered one is
// guessed and the guess moves. Score: 1 - (largest change / kScale), clamped.
class ConsistencyMethod : public Method {
public:
    static constexpr double kScale = 0.2;
    ConsistencyMethod(game_face::FaceTracker* tracker, std::vector<Perturbation> perturbations)
        : tracker_(tracker), perturbations_(std::move(perturbations)) {}
    QString name() const override { return QStringLiteral("cons"); }
    double defaultThreshold() const override { return 0.7; }
    Scores score(const WorkFrame& frame) override;
    // The largest change of each blendshape in the last score().
    const std::map<std::string, float>& changes() const { return changes_; }

private:
    game_face::FaceTracker* tracker_;
    std::vector<Perturbation> perturbations_;
    std::map<std::string, float> changes_;
};

} // namespace occlusion
