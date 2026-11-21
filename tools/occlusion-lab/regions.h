#pragma once

// Face regions whose blendshapes go wrong when they're covered, built from
// MediaPipe face mesh landmarks. Left and right are the subject's (MediaPipe's
// FACEMESH_LEFT_* sets), so the left regions are on the image's right.

#include <QImage>
#include <QPointF>
#include <QPolygonF>
#include <QSize>

#include <array>
#include <string_view>
#include <vector>

namespace occlusion {

enum Region { BrowRight, BrowLeft, EyeRight, EyeLeft, Mouth, kRegionCount };

std::string_view regionName(int region);  // "brow.right", ...
int regionFromName(std::string_view name);  // -1 if unknown

struct RegionMask {
    QPolygonF outer;
    QPolygonF inner;  // a hole (eyes: the eye itself); may be empty
    std::vector<QPoint> pixels;
};

// points: the 478 landmarks in the pixels of an image of `size`.
RegionMask buildRegion(int region, const std::vector<QPointF>& points, QSize size);

// Landmark indices of a region's outline, for fitting transforms.
const std::vector<int>& regionOutline(int region);

// Both cheeks (convex hulls of cheek landmarks): the skin colour reference.
std::vector<QPoint> cheekPixels(const std::vector<QPointF>& points, QSize size);
std::array<QPolygonF, 2> cheekPolygons(const std::vector<QPointF>& points);

} // namespace occlusion
