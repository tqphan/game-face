#include "methods.h"

#include <QPainter>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace occlusion {

namespace {

struct Ycc {
    double y, cr, cb;
};

Ycc toYcc(double r, double g, double b)
{
    return {0.299 * r + 0.587 * g + 0.114 * b,
            0.5 * r - 0.4187 * g - 0.0813 * b,
            -0.1687 * r - 0.3313 * g + 0.5 * b};
}

Ycc pixelYcc(const QImage& img, int x, int y)
{
    const uchar* p = img.constScanLine(y) + x * 3;
    return toYcc(p[0], p[1], p[2]);
}

// Bilinear sample of an RGB888 image; false outside it.
bool sampleYcc(const QImage& img, double x, double y, Ycc* out)
{
    if (x < 0 || y < 0 || x > img.width() - 1.001 || y > img.height() - 1.001)
        return false;
    const int x0 = static_cast<int>(x);
    const int y0 = static_cast<int>(y);
    const double fx = x - x0;
    const double fy = y - y0;
    double c[3] = {0, 0, 0};
    const double w[4] = {(1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy};
    for (int k = 0; k < 4; ++k) {
        const uchar* p = img.constScanLine(y0 + k / 2) + (x0 + k % 2) * 3;
        for (int ch = 0; ch < 3; ++ch)
            c[ch] += w[k] * p[ch];
    }
    *out = toYcc(c[0], c[1], c[2]);
    return true;
}

double median(std::vector<double> v)
{
    if (v.empty())
        return 0;
    auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
    std::nth_element(v.begin(), mid, v.end());
    return *mid;
}

double mad(const std::vector<double>& v, double m)
{
    std::vector<double> d;
    d.reserve(v.size());
    for (double x : v)
        d.push_back(std::abs(x - m));
    return median(std::move(d));
}

// Least-squares affine map from `from` to `to`: x' = a[0]x + a[1]y + a[2],
// y' = a[3]x + a[4]y + a[5].
std::array<double, 6> fitAffine(const std::vector<QPointF>& from, const std::vector<QPointF>& to)
{
    double m[3][3] = {};
    double bx[3] = {};
    double by[3] = {};
    for (std::size_t i = 0; i < from.size(); ++i) {
        const double v[3] = {from[i].x(), from[i].y(), 1.0};
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c)
                m[r][c] += v[r] * v[c];
            bx[r] += v[r] * to[i].x();
            by[r] += v[r] * to[i].y();
        }
    }
    auto det3 = [](const double a[3][3]) {
        return a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1])
             - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0])
             + a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
    };
    const double d = det3(m);
    std::array<double, 6> out = {1, 0, 0, 0, 1, 0};
    if (std::abs(d) < 1e-9)
        return out;
    for (int k = 0; k < 3; ++k) {
        double mx[3][3], my[3][3];
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) {
                mx[r][c] = c == k ? bx[r] : m[r][c];
                my[r][c] = c == k ? by[r] : m[r][c];
            }
        out[static_cast<std::size_t>(k)] = det3(mx) / d;
        out[static_cast<std::size_t>(3 + k)] = det3(my) / d;
    }
    return out;
}

} // namespace

std::optional<WorkFrame> makeWorkFrame(const QImage& rgb, const game_face::FaceFrame& face)
{
    if (!face.face_found || face.landmarks.size() < 478)
        return std::nullopt;
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (const auto& l : face.landmarks) {
        x0 = std::min(x0, double(l.x) * rgb.width());
        x1 = std::max(x1, double(l.x) * rgb.width());
        y0 = std::min(y0, double(l.y) * rgb.height());
        y1 = std::max(y1, double(l.y) * rgb.height());
    }
    const double side = 1.5 * std::max(x1 - x0, y1 - y0);
    const QPointF c((x0 + x1) / 2, (y0 + y1) / 2);
    WorkFrame f;
    f.crop = QRectF(c.x() - side / 2, c.y() - side / 2, side, side);
    // copy() fills pixels outside the image with zeros.
    f.image = rgb.copy(f.crop.toAlignedRect())
                  .scaled(kWorkSize, kWorkSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                  .convertToFormat(QImage::Format_RGB888);
    const QRect aligned = f.crop.toAlignedRect();
    const double sx = double(kWorkSize) / aligned.width();
    const double sy = double(kWorkSize) / aligned.height();
    f.points.reserve(face.landmarks.size());
    for (const auto& l : face.landmarks)
        f.points.emplace_back((l.x * rgb.width() - aligned.left()) * sx, (l.y * rgb.height() - aligned.top()) * sy);
    const QSize size(kWorkSize, kWorkSize);
    for (int r = 0; r < kRegionCount; ++r)
        f.regions[static_cast<std::size_t>(r)] = buildRegion(r, f.points, size);
    f.cheeks = cheekPixels(f.points, size);
    for (const auto& b : face.blendshapes)
        f.blendshapes[b.name] = b.score;
    f.source = rgb;
    return f;
}

QImage perturb(const QImage& image, const Perturbation& p)
{
    QImage out(image.size(), QImage::Format_RGB888);
    out.fill(Qt::black);
    QPainter painter(&out);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const double w = image.width(), h = image.height();
    painter.translate(w / 2 + p.shift * w, h / 2 + p.shift * w);
    painter.rotate(p.angle);
    const double s = 1.0 / (1.0 - 2.0 * p.zoom);
    painter.scale(s, s);
    painter.translate(-w / 2, -h / 2);
    painter.drawImage(0, 0, image);
    painter.end();
    return out;
}

QImage cameraFrame(const QImage& image, std::uint32_t& seed)
{
    auto next = [&] {
        seed = seed * 1664525u + 1013904223u;
        return seed >> 8;
    };
    const double dx = (int(next() % 1401) - 700) / 1000.0;
    const double dy = (int(next() % 1401) - 700) / 1000.0;
    const double angle = (int(next() % 601) - 300) / 1000.0;
    QImage frame(image.size(), QImage::Format_RGB888);
    frame.fill(Qt::black);
    {
        QPainter p(&frame);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.translate(image.width() / 2.0 + dx, image.height() / 2.0 + dy);
        p.rotate(angle);
        p.translate(-image.width() / 2.0, -image.height() / 2.0);
        p.drawImage(0, 0, image);
    }
    for (int y = 0; y < frame.height(); ++y) {
        uchar* line = frame.scanLine(y);
        for (int x = 0; x < frame.width() * 3; ++x)
            line[x] = static_cast<uchar>(std::clamp(int(line[x]) + int(next() % 9) - 4, 0, 255));
    }
    return frame;
}

std::vector<int> blendshapeRegions(const std::string& name)
{
    auto starts = [&](const char* s) { return name.rfind(s, 0) == 0; };
    auto ends = [&](const char* s) {
        const std::size_t n = std::strlen(s);
        return name.size() >= n && name.compare(name.size() - n, n, s) == 0;
    };
    if (starts("brow")) {
        if (ends("Left"))
            return {BrowLeft};
        if (ends("Right"))
            return {BrowRight};
        return {BrowLeft, BrowRight};
    }
    if (starts("eye"))
        return {ends("Left") ? EyeLeft : EyeRight};
    if (starts("mouth") || starts("jaw") || name == "cheekPuff")
        return {Mouth};
    return {};
}

// ------------------------------------------------------------------ consistency

Scores ConsistencyMethod::score(const WorkFrame& frame)
{
    Scores out;
    out.fill(kNoScore);
    changes_.clear();
    std::array<double, kRegionCount> worst{};
    int runs = 0;
    for (const Perturbation& p : perturbations_) {
        // The whole frame: perturbing only the face crop changes the
        // blendshapes even when nothing covers the face.
        const QImage img = perturb(frame.source, p);
        auto face = tracker_->detect({img.constBits(), img.width(), img.height(), static_cast<int>(img.bytesPerLine())}, 0);
        if (!face || !face->face_found)
            continue;
        ++runs;
        for (const auto& b : face->blendshapes) {
            const auto base = frame.blendshapes.find(b.name);
            if (base == frame.blendshapes.end())
                continue;
            const float d = std::abs(b.score - base->second);
            float& c = changes_[b.name];
            c = std::max(c, d);
            for (int r : blendshapeRegions(b.name))
                worst[static_cast<std::size_t>(r)] = std::max(worst[static_cast<std::size_t>(r)], double(d));
        }
    }
    if (runs == 0)
        return out;
    for (int r = 0; r < kRegionCount; ++r)
        out[static_cast<std::size_t>(r)] = std::clamp(1.0 - worst[static_cast<std::size_t>(r)] / kScale, 0.0, 1.0);
    return out;
}

// ------------------------------------------------------------------ skin

Scores SkinColourMethod::score(const WorkFrame& frame)
{
    Scores out;
    out.fill(kNoScore);
    std::vector<double> ys, crs, cbs;
    for (const QPoint& p : frame.cheeks) {
        const Ycc v = pixelYcc(frame.image, p.x(), p.y());
        ys.push_back(v.y);
        crs.push_back(v.cr);
        cbs.push_back(v.cb);
    }
    if (ys.size() < 20) {
        overlay_ = {};
        return out;
    }
    const double my = median(ys), mcr = median(crs), mcb = median(cbs);
    const double tcr = 3 * 1.4826 * mad(crs, mcr) + 4;
    const double tcb = 3 * 1.4826 * mad(cbs, mcb) + 4;
    auto skin = [&](const Ycc& v) {
        return std::abs(v.cr - mcr) < tcr && std::abs(v.cb - mcb) < tcb && v.y > 0.3 * my && v.y < 1.8 * my;
    };

    overlay_ = QImage(frame.image.size(), QImage::Format_Grayscale8);
    for (int y = 0; y < overlay_.height(); ++y) {
        uchar* line = overlay_.scanLine(y);
        for (int x = 0; x < overlay_.width(); ++x)
            line[x] = skin(pixelYcc(frame.image, x, y)) ? 255 : 0;
    }
    for (int r = 0; r < kRegionCount; ++r) {
        const auto& px = frame.regions[static_cast<std::size_t>(r)].pixels;
        if (px.empty())
            continue;
        int n = 0;
        for (const QPoint& p : px)
            n += overlay_.constScanLine(p.y())[p.x()] ? 1 : 0;
        out[static_cast<std::size_t>(r)] = double(n) / double(px.size());
    }
    return out;
}

// ------------------------------------------------------------------ segmenter

Scores SegmenterMethod::score(const WorkFrame& frame)
{
    Scores out;
    out.fill(kNoScore);
    error_.clear();
    if (!segmenter_->segment(frame.image, &masks_, &error_)) {
        overlay_ = {};
        return out;
    }
    overlay_ = masks_[SegFaceSkin];
    for (int r = 0; r < kRegionCount; ++r) {
        const auto& px = frame.regions[static_cast<std::size_t>(r)].pixels;
        if (px.empty())
            continue;
        double sum = 0;
        for (const QPoint& p : px)
            sum += overlay_.constScanLine(p.y())[p.x()];
        out[static_cast<std::size_t>(r)] = sum / (255.0 * double(px.size()));
    }

    if (zoom_mouth_ && !frame.source.isNull()) {
        // The mouth's pixels in the full frame, then a square crop 2.5 times
        // the mouth's size around them.
        const auto& px = frame.regions[Mouth].pixels;
        const QRect aligned = frame.crop.toAlignedRect();
        const double k = double(aligned.width()) / kWorkSize;
        std::vector<QPointF> src;
        double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
        for (const QPoint& p : px) {
            const QPointF s(aligned.left() + (p.x() + 0.5) * k, aligned.top() + (p.y() + 0.5) * k);
            src.push_back(s);
            x0 = std::min(x0, s.x());
            x1 = std::max(x1, s.x());
            y0 = std::min(y0, s.y());
            y1 = std::max(y1, s.y());
        }
        if (!src.empty()) {
            const double side = 2.5 * std::max(x1 - x0, y1 - y0);
            const QRect box = QRectF((x0 + x1 - side) / 2, (y0 + y1 - side) / 2, side, side).toAlignedRect();
            const QImage crop = frame.source.copy(box).scaled(256, 256, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            std::vector<QImage> masks;
            if (segmenter_->segment(crop, &masks, &error_)) {
                double sum = 0;
                for (const QPointF& s : src) {
                    const int mx = std::clamp(int((s.x() - box.left()) * 256.0 / box.width()), 0, 255);
                    const int my = std::clamp(int((s.y() - box.top()) * 256.0 / box.height()), 0, 255);
                    sum += masks[SegFaceSkin].constScanLine(my)[mx];
                }
                out[Mouth] = std::min(out[Mouth], sum / (255.0 * double(src.size())));
            }
        }
    }
    return out;
}

// ------------------------------------------------------------------ reference

namespace {

QImage smallImage(const QImage& img)
{
    // Half size: blurs away pixel noise and small misalignments.
    return img.scaled(img.width() / 2, img.height() / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
        .convertToFormat(QImage::Format_RGB888);
}

} // namespace

QImage halfSize(const QImage& image)
{
    return smallImage(image);
}

double regionSimilarity(const WorkFrame& reference, const QImage& reference_small, const WorkFrame& frame,
                        const QImage& frame_small, int region, QImage* overlay)
{
    const auto& outline = regionOutline(region);
    std::vector<QPointF> from, to;
    for (int i : outline) {
        from.push_back(reference.points[static_cast<std::size_t>(i)]);
        to.push_back(frame.points[static_cast<std::size_t>(i)]);
    }
    const auto a = fitAffine(from, to);

    std::vector<Ycc> ref, cur;
    std::vector<QPoint> where;
    for (const QPoint& p : reference.regions[static_cast<std::size_t>(region)].pixels) {
        const double cx = a[0] * p.x() + a[1] * p.y() + a[2];
        const double cy = a[3] * p.x() + a[4] * p.y() + a[5];
        Ycc rv, cv;
        if (!sampleYcc(reference_small, p.x() / 2.0, p.y() / 2.0, &rv) || !sampleYcc(frame_small, cx / 2.0, cy / 2.0, &cv))
            continue;
        ref.push_back(rv);
        cur.push_back(cv);
        where.emplace_back(static_cast<int>(cx), static_cast<int>(cy));
    }
    if (ref.size() < 20)
        return kNoScore;

    const double n = double(ref.size());
    double mr = 0, mc = 0;
    for (std::size_t i = 0; i < ref.size(); ++i) {
        mr += ref[i].y;
        mc += cur[i].y;
    }
    mr /= n;
    mc /= n;
    double sxy = 0, sxx = 0, syy = 0, chroma = 0;
    for (std::size_t i = 0; i < ref.size(); ++i) {
        const double dr = ref[i].y - mr, dc = cur[i].y - mc;
        sxy += dr * dc;
        sxx += dr * dr;
        syy += dc * dc;
        chroma += std::hypot(ref[i].cr - cur[i].cr, ref[i].cb - cur[i].cb);
    }
    // A variance floor keeps flat regions from correlating on noise.
    const double floor = n * 4.0;
    const double ncc = sxy / std::sqrt(std::max(sxx, floor) * std::max(syy, floor));
    chroma /= n;

    if (overlay) {
        // Dark where the aligned pixel differs from the reference.
        const double gain = std::sqrt(syy > 0 ? sxx / syy : 1.0);
        for (std::size_t i = 0; i < ref.size(); ++i) {
            const QPoint& q = where[i];
            if (!overlay->rect().contains(q))
                continue;
            const double dy = std::abs((cur[i].y - mc) * gain - (ref[i].y - mr));
            const double dc = std::hypot(ref[i].cr - cur[i].cr, ref[i].cb - cur[i].cb);
            const int v = std::clamp(255 - static_cast<int>(dy * 3 + dc * 4), 0, 255);
            overlay->scanLine(q.y())[q.x()] = static_cast<uchar>(v);
        }
    }
    return std::max(0.0, ncc) * std::exp(-chroma / 12.0);
}

void ReferenceMethod::setReference(const WorkFrame& frame)
{
    reference_ = frame;
    reference_small_ = smallImage(frame.image);
}

Scores ReferenceMethod::score(const WorkFrame& frame)
{
    Scores out;
    out.fill(kNoScore);
    overlay_ = QImage(frame.image.size(), QImage::Format_Grayscale8);
    overlay_.fill(255);
    if (!reference_)
        return out;
    const QImage small = smallImage(frame.image);
    for (int r = 0; r < kRegionCount; ++r)
        out[static_cast<std::size_t>(r)] = regionSimilarity(*reference_, reference_small_, frame, small, r, &overlay_);
    return out;
}

} // namespace occlusion
