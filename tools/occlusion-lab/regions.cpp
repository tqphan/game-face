#include "regions.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>

namespace occlusion {

namespace {

struct Spec {
    std::string_view name;
    std::vector<int> outline;
    double sx, sy;      // outer polygon: outline scaled about its centroid
    double hole_scale;  // 0: no hole
};

const std::array<Spec, kRegionCount>& specs()
{
    static const std::array<Spec, kRegionCount> s = {{
        {"brow.right", {70, 63, 105, 66, 107, 55, 65, 52, 53, 46}, 1.2, 2.4, 0},
        {"brow.left", {300, 293, 334, 296, 336, 285, 295, 282, 283, 276}, 1.2, 2.4, 0},
        {"eye.right", {33, 246, 161, 160, 159, 158, 157, 173, 133, 155, 154, 153, 145, 144, 163, 7}, 1.4, 2.4, 1.05},
        {"eye.left", {263, 466, 388, 387, 386, 385, 384, 398, 362, 382, 381, 380, 374, 373, 390, 249}, 1.4, 2.4, 1.05},
        {"mouth", {61, 185, 40, 39, 37, 0, 267, 269, 270, 409, 291, 375, 321, 405, 314, 17, 84, 181, 91, 146}, 1.25, 1.6, 0},
    }};
    return s;
}

QPolygonF scaled(const std::vector<int>& indices, const std::vector<QPointF>& points, double sx, double sy)
{
    QPointF c(0, 0);
    for (int i : indices)
        c += points[static_cast<std::size_t>(i)];
    c /= static_cast<double>(indices.size());
    QPolygonF poly;
    for (int i : indices) {
        const QPointF d = points[static_cast<std::size_t>(i)] - c;
        poly << c + QPointF(d.x() * sx, d.y() * sy);
    }
    return poly;
}

std::vector<QPoint> rasterize(const QPainterPath& path, QSize size)
{
    QImage mask(size, QImage::Format_Grayscale8);
    mask.fill(0);
    {
        QPainter p(&mask);
        p.setRenderHint(QPainter::Antialiasing, false);
        p.fillPath(path, Qt::white);
    }
    const QRect box = path.boundingRect().toAlignedRect().intersected(mask.rect());
    std::vector<QPoint> pixels;
    for (int y = box.top(); y <= box.bottom(); ++y) {
        const uchar* row = mask.constScanLine(y);
        for (int x = box.left(); x <= box.right(); ++x)
            if (row[x] > 127)
                pixels.emplace_back(x, y);
    }
    return pixels;
}

QPolygonF convexHull(std::vector<QPointF> pts)
{
    std::ranges::sort(pts, [](const QPointF& a, const QPointF& b) {
        return a.x() < b.x() || (a.x() == b.x() && a.y() < b.y());
    });
    auto cross = [](const QPointF& o, const QPointF& a, const QPointF& b) {
        return (a.x() - o.x()) * (b.y() - o.y()) - (a.y() - o.y()) * (b.x() - o.x());
    };
    std::vector<QPointF> hull(2 * pts.size());
    std::size_t k = 0;
    for (const auto& p : pts) {
        while (k >= 2 && cross(hull[k - 2], hull[k - 1], p) <= 0)
            --k;
        hull[k++] = p;
    }
    for (std::size_t i = pts.size() - 1, t = k + 1; i-- > 0;) {
        while (k >= t && cross(hull[k - 2], hull[k - 1], pts[i]) <= 0)
            --k;
        hull[k++] = pts[i];
    }
    hull.resize(k > 0 ? k - 1 : 0);
    return QPolygonF(QList<QPointF>(hull.begin(), hull.end()));
}

// Cheek areas below the eyes, away from the nose, mouth and jaw line.
const std::array<std::vector<int>, 2> kCheeks = {{
    {50, 101, 118, 117, 123, 147, 187, 205, 36, 142},
    {280, 330, 347, 346, 352, 376, 411, 425, 266, 371},
}};

} // namespace

std::string_view regionName(int region)
{
    return specs()[static_cast<std::size_t>(region)].name;
}

int regionFromName(std::string_view name)
{
    for (int i = 0; i < kRegionCount; ++i)
        if (specs()[static_cast<std::size_t>(i)].name == name)
            return i;
    return -1;
}

const std::vector<int>& regionOutline(int region)
{
    return specs()[static_cast<std::size_t>(region)].outline;
}

RegionMask buildRegion(int region, const std::vector<QPointF>& points, QSize size)
{
    const Spec& s = specs()[static_cast<std::size_t>(region)];
    RegionMask m;
    m.outer = scaled(s.outline, points, s.sx, s.sy);
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    path.addPolygon(m.outer);
    if (s.hole_scale > 0) {
        m.inner = scaled(s.outline, points, s.hole_scale, s.hole_scale);
        path.addPolygon(m.inner);
    }
    m.pixels = rasterize(path, size);
    return m;
}

std::array<QPolygonF, 2> cheekPolygons(const std::vector<QPointF>& points)
{
    std::array<QPolygonF, 2> out;
    for (std::size_t c = 0; c < 2; ++c) {
        std::vector<QPointF> pts;
        for (int i : kCheeks[c])
            pts.push_back(points[static_cast<std::size_t>(i)]);
        out[c] = convexHull(std::move(pts));
    }
    return out;
}

std::vector<QPoint> cheekPixels(const std::vector<QPointF>& points, QSize size)
{
    QPainterPath path;
    for (const auto& poly : cheekPolygons(points))
        path.addPolygon(poly);
    return rasterize(path, size);
}

} // namespace occlusion
