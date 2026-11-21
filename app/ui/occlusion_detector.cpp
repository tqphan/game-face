#include "occlusion_detector.h"

#include <game_face/core/image_segmenter.h>

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <future>
#include <limits>

using game_face::FaceRegion;
using game_face::kFaceRegionCount;
using game_face::RegionValues;

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

struct Ycc {
    double y, cr, cb;
};

Ycc toYcc(double r, double g, double b)
{
    return {0.299 * r + 0.587 * g + 0.114 * b, 0.5 * r - 0.4187 * g - 0.0813 * b, -0.1687 * r - 0.3313 * g + 0.5 * b};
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
    const double w[4] = {(1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy};
    double c[3] = {0, 0, 0};
    for (int k = 0; k < 4; ++k) {
        const uchar* p = img.constScanLine(y0 + k / 2) + (x0 + k % 2) * 3;
        for (int ch = 0; ch < 3; ++ch)
            c[ch] += w[k] * p[ch];
    }
    *out = toYcc(c[0], c[1], c[2]);
    return true;
}

// Least-squares affine map from `from` to `to`: x' = a0 x + a1 y + a2,
// y' = a3 x + a4 y + a5.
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
        return a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0])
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

QPolygonF scaledOutline(std::span<const int> outline, const std::vector<QPointF>& points, double sx, double sy)
{
    QPointF c(0, 0);
    for (int i : outline)
        c += points[static_cast<std::size_t>(i)];
    c /= static_cast<double>(outline.size());
    QPolygonF poly;
    for (int i : outline) {
        const QPointF d = points[static_cast<std::size_t>(i)] - c;
        poly << c + QPointF(d.x() * sx, d.y() * sy);
    }
    return poly;
}

std::vector<QPoint> regionPixels(FaceRegion region, const std::vector<QPointF>& points, int size)
{
    const auto& shape = game_face::faceRegionShape(region);
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    path.addPolygon(scaledOutline(shape.outline, points, shape.scale_x, shape.scale_y));
    if (shape.hole_scale > 0)
        path.addPolygon(scaledOutline(shape.outline, points, shape.hole_scale, shape.hole_scale));
    const QRect box = path.boundingRect().toAlignedRect().intersected(QRect(0, 0, size, size));
    std::vector<QPoint> pixels;
    if (box.isEmpty())
        return pixels;
    QImage mask(box.size(), QImage::Format_Grayscale8);
    mask.fill(0);
    {
        QPainter p(&mask);
        p.translate(-box.topLeft());
        p.fillPath(path, Qt::white);
    }
    for (int y = 0; y < mask.height(); ++y) {
        const uchar* row = mask.constScanLine(y);
        for (int x = 0; x < mask.width(); ++x)
            if (row[x] > 127)
                pixels.emplace_back(box.left() + x, box.top() + y);
    }
    return pixels;
}

} // namespace

// ------------------------------------------------------------------ segmenter

struct OcclusionDetector::Segmentation {
    std::unique_ptr<game_face::ImageSegmenter> segmenter;

    // Per region, the mean face-skin confidence over its pixels.
    RegionValues score(const Job& job)
    {
        RegionValues out;
        out.fill(kNaN);
        auto masks = segmenter->segment(
            {job.image.constBits(), job.image.width(), job.image.height(), static_cast<int>(job.image.bytesPerLine())});
        if (!masks)
            return out;
        const auto& skin = masks->classes[game_face::ImageSegmenter::FaceSkin];
        for (std::size_t r = 0; r < kFaceRegionCount; ++r) {
            const auto& px = job.pixels[r];
            if (px.empty())
                continue;
            double sum = 0;
            for (const QPoint& p : px)
                sum += skin[static_cast<std::size_t>(p.y()) * static_cast<std::size_t>(masks->width)
                            + static_cast<std::size_t>(p.x())];
            out[r] = sum / static_cast<double>(px.size());
        }
        return out;
    }
};

OcclusionDetector::OcclusionDetector() = default;

OcclusionDetector::~OcclusionDetector()
{
    if (thread_.joinable()) {
        {
            std::lock_guard lock(mutex_);
            quit_ = true;
        }
        wake_.notify_all();
        thread_.join();
    }
}

QString OcclusionDetector::start(const std::filesystem::path& library_path, const std::filesystem::path& model_path,
                                 bool synchronous)
{
    synchronous_ = synchronous;
    if (synchronous) {
        auto created = game_face::ImageSegmenter::create(library_path, model_path);
        if (!created)
            return QString::fromStdString(created.error().message);
        segmentation_ = std::make_unique<Segmentation>();
        segmentation_->segmenter = std::move(*created);
        started_ = true;
        return {};
    }
    // The segmenter is made and used on its own thread.
    std::promise<QString> ready;
    auto result = ready.get_future();
    segmentation_ = std::make_unique<Segmentation>();
    thread_ = std::thread([this, library_path, model_path, &ready] {
        auto created = game_face::ImageSegmenter::create(library_path, model_path);
        if (!created) {
            ready.set_value(QString::fromStdString(created.error().message));
            return;
        }
        segmentation_->segmenter = std::move(*created);
        ready.set_value({});
        run();
    });
    const QString error = result.get();
    if (!error.isEmpty()) {
        thread_.join();
        segmentation_.reset();
        return error;
    }
    started_ = true;
    return {};
}

void OcclusionDetector::run()
{
    for (;;) {
        Job job;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] { return quit_ || job_.has_value(); });
            if (quit_)
                return;
            job = std::move(*job_);
            job_.reset();
        }
        const RegionValues scores = segmentation_->score(job);
        std::lock_guard lock(mutex_);
        verdict_.emplace(scores, job.generation);
    }
}

std::optional<OcclusionDetector::View> OcclusionDetector::makeView(const QImage& image,
                                                                   const std::vector<game_face::Landmark>& landmarks)
{
    if (landmarks.size() < 478 || image.isNull())
        return std::nullopt;
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (const auto& l : landmarks) {
        x0 = std::min(x0, double(l.x) * image.width());
        x1 = std::max(x1, double(l.x) * image.width());
        y0 = std::min(y0, double(l.y) * image.height());
        y1 = std::max(y1, double(l.y) * image.height());
    }
    // A square 1.5 times the face, as occlusion-lab tuned it.
    const double side = 1.5 * std::max(x1 - x0, y1 - y0);
    if (side < 8)
        return std::nullopt;
    const QRect crop = QRectF((x0 + x1 - side) / 2, (y0 + y1 - side) / 2, side, side).toAlignedRect();
    View v;
    // copy() fills pixels outside the image with zeros.
    v.image = image.copy(crop)
                  .scaled(kSize, kSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                  .convertToFormat(QImage::Format_RGB888);
    v.half = v.image.scaled(kSize / 2, kSize / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const double sx = double(kSize) / crop.width();
    const double sy = double(kSize) / crop.height();
    v.points.reserve(landmarks.size());
    for (const auto& l : landmarks)
        v.points.emplace_back((l.x * image.width() - crop.left()) * sx, (l.y * image.height() - crop.top()) * sy);
    for (std::size_t r = 0; r < kFaceRegionCount; ++r)
        v.pixels[r] = regionPixels(static_cast<FaceRegion>(r), v.points, kSize);
    return v;
}

namespace {

// How alike a region looks in two views (0..1): aligned by an affine fit of
// its outline landmarks, then luminance correlation times chroma similarity.
template <class V>
double similarity(const V& a, const V& b, FaceRegion region)
{
    const auto outline = game_face::faceRegionShape(region).outline;
    std::vector<QPointF> from, to;
    for (int i : outline) {
        from.push_back(a.points[static_cast<std::size_t>(i)]);
        to.push_back(b.points[static_cast<std::size_t>(i)]);
    }
    const auto m = fitAffine(from, to);
    double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0, chroma = 0;
    int n = 0;
    for (const QPoint& p : a.pixels[static_cast<std::size_t>(region)]) {
        const double bx = m[0] * p.x() + m[1] * p.y() + m[2];
        const double by = m[3] * p.x() + m[4] * p.y() + m[5];
        Ycc va, vb;
        if (!sampleYcc(a.half, p.x() / 2.0, p.y() / 2.0, &va) || !sampleYcc(b.half, bx / 2.0, by / 2.0, &vb))
            continue;
        sa += va.y;
        sb += vb.y;
        saa += va.y * va.y;
        sbb += vb.y * vb.y;
        sab += va.y * vb.y;
        chroma += std::hypot(va.cr - vb.cr, va.cb - vb.cb);
        ++n;
    }
    if (n < 20)
        return kNaN;
    const double N = n;
    const double cov = sab - sa * sb / N;
    const double var_a = saa - sa * sa / N;
    const double var_b = sbb - sb * sb / N;
    // A variance floor keeps flat regions from correlating on noise.
    const double floor = N * 4.0;
    const double ncc = cov / std::sqrt(std::max(var_a, floor) * std::max(var_b, floor));
    return std::max(0.0, ncc) * std::exp(-(chroma / N) / 12.0);
}

} // namespace

void OcclusionDetector::collect()
{
    std::optional<std::pair<RegionValues, int>> verdict;
    {
        std::lock_guard lock(mutex_);
        verdict.swap(verdict_);
    }
    if (!verdict)
        return;
    pending_ = false;
    if (verdict->second == generation_)
        gate_.applyJudgement(verdict->first);
}

const game_face::RegionFlags& OcclusionDetector::update(const QImage& image,
                                                        const std::vector<game_face::Landmark>& landmarks,
                                                        double time_ms)
{
    if (!started_)
        return gate_.covered();
    collect();
    auto view = makeView(image, landmarks);
    if (!view)
        return gate_.covered();

    RegionValues sim;
    sim.fill(kNaN);
    if (judged_)
        for (std::size_t r = 0; r < kFaceRegionCount; ++r)
            sim[r] = similarity(*judged_, *view, static_cast<FaceRegion>(r));
    if (!gate_.wantsJudgement(sim, time_ms, pending_))
        return gate_.covered();

    gate_.judgementStarted(time_ms);
    ++judgements_;
    Job job{view->image, view->pixels, generation_};
    judged_ = std::move(view);
    if (synchronous_) {
        gate_.applyJudgement(segmentation_->score(job));
        return gate_.covered();
    }
    pending_ = true;
    {
        std::lock_guard lock(mutex_);
        job_ = std::move(job);
    }
    wake_.notify_one();
    return gate_.covered();
}

void OcclusionDetector::reset()
{
    gate_.reset();
    judged_.reset();
    ++generation_;
    // A verdict still running belongs to the old generation; pending_ stays
    // until it arrives so jobs don't pile up.
}
