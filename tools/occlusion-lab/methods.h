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
#include <limits>
#include <optional>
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
};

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
    explicit SegmenterMethod(Segmenter* segmenter) : segmenter_(segmenter) {}
    QString name() const override { return QStringLiteral("seg"); }
    double defaultThreshold() const override { return 0.5; }
    Scores score(const WorkFrame& frame) override;
    QImage overlay() const override { return overlay_; }
    const std::vector<QImage>& masks() const { return masks_; }
    QString lastError() const { return error_; }

private:
    Segmenter* segmenter_;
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

} // namespace occlusion
