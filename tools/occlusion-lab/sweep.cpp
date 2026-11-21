#include "sweep.h"

#include <QDir>
#include <QFile>
#include <QPainter>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

namespace occlusion {

namespace {

std::vector<QPointF> sourcePoints(const game_face::FaceFrame& face, QSize size)
{
    std::vector<QPointF> pts;
    pts.reserve(face.landmarks.size());
    for (const auto& l : face.landmarks)
        pts.emplace_back(l.x * size.width(), l.y * size.height());
    return pts;
}

QRectF bounds(const std::vector<QPoint>& pixels)
{
    if (pixels.empty())
        return {};
    int x0 = pixels[0].x(), x1 = x0, y0 = pixels[0].y(), y1 = y0;
    for (const QPoint& p : pixels) {
        x0 = std::min(x0, p.x());
        x1 = std::max(x1, p.x());
        y0 = std::min(y0, p.y());
        y1 = std::max(y1, p.y());
    }
    return QRectF(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
}

std::map<std::string, float> shapes(const game_face::FaceFrame& face)
{
    std::map<std::string, float> out;
    for (const auto& b : face.blendshapes)
        out[b.name] = b.score;
    return out;
}

bool inGroup(int region, const std::string& name)
{
    auto starts = [&](const char* p) { return name.rfind(p, 0) == 0; };
    switch (region) {
    case BrowLeft:
    case BrowRight:
        return starts("brow");
    case EyeLeft:
    case EyeRight:
        return starts("eye");
    case Mouth:
        return starts("mouth") || starts("jaw") || name == "cheekPuff";
    default:
        return false;
    }
}

bool endsWith(const std::string& s, const char* suffix)
{
    const std::size_t n = std::strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

// Perturbations of the whole frame, large and small.
const std::vector<Perturbation> kFull = {
    {"rot5p", 5, 0, 0}, {"rot5m", -5, 0, 0}, {"shift3", 0, 0.03, 0}, {"zoom4", 0, 0, 0.04},
    {"rot2p", 2, 0, 0}, {"rot2m", -2, 0, 0}, {"shift1", 0, 0.01, 0}, {"zoom1", 0, 0, 0.015},
};
// Perturbations of the 320x320 face crop instead (cheaper to make; "crop"
// alone measures what cropping changes).
const std::vector<Perturbation> kCrop = {
    {"crop", 0, 0, 0}, {"crop_rot5p", 5, 0, 0}, {"crop_shift3", 0, 0.03, 0},
};

// A simulated clip of a still face: per frame, sensor noise (uniform +-4) and
// sub-pixel head motion (+-0.7 px, +-0.3 degrees), through the video-mode
// tracker. Returns each blendshape's range over the frames after the first two.
std::map<std::string, std::pair<float, float>> noisyClip(Lab& lab, const QImage& image, std::int64_t* clock)
{
    std::map<std::string, std::pair<float, float>> range;  // min, max
    std::uint32_t seed = 12345;
    for (int f = 0; f < 10; ++f) {
        const QImage frame = cameraFrame(image, seed);
        *clock += 33;
        auto face = lab.video_tracker->detect(
            {frame.constBits(), frame.width(), frame.height(), static_cast<int>(frame.bytesPerLine())}, *clock);
        if (f < 2 || !face || !face->face_found)
            continue;
        for (const auto& b : face->blendshapes) {
            auto [it, fresh] = range.try_emplace(b.name, b.score, b.score);
            if (!fresh) {
                it->second.first = std::min(it->second.first, b.score);
                it->second.second = std::max(it->second.second, b.score);
            }
        }
    }
    return range;
}

// Pixels a texture patch comes from, in its image.
std::optional<QImage> patch(Lab& lab, const QString& path, const char* kind)
{
    const QImage image(path);
    if (image.isNull())
        return std::nullopt;
    QString error;
    game_face::FaceFrame face;
    if (!lab.track(image, &error, &face) || !face.face_found)
        return std::nullopt;
    const auto pts = sourcePoints(face, image.size());
    QRectF r;
    if (std::strcmp(kind, "hand") == 0) {
        const QRectF m = bounds(buildRegion(Mouth, pts, image.size()).pixels);
        r = QRectF(m.center().x() - m.width() * 0.7, m.center().y() - m.height() * 0.7, m.width() * 1.4, m.height() * 1.4);
    } else {
        const QRectF b = bounds(buildRegion(BrowRight, pts, image.size()).pixels)
                             .united(bounds(buildRegion(BrowLeft, pts, image.size()).pixels));
        r = QRectF(b.left(), b.top() - b.height(), b.width(), b.height() * 1.8);
    }
    return image.copy(r.toAlignedRect()).convertToFormat(QImage::Format_RGB888);
}

} // namespace

int runSweep(Lab& lab, const SweepOptions& o)
{
    QString error;
    const auto samples = loadDataset(o.dataset, &error);
    std::map<QString, std::map<QString, QString>> files;  // person -> name -> path
    for (const auto& s : samples)
        files[s.person][s.name] = s.path;

    QFile csv(o.csv);
    if (!csv.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        std::fprintf(stderr, "error: can't write %s\n", qPrintable(o.csv));
        return 1;
    }
    QTextStream out(&csv);
    out << "person,base,region,direction,texture,target,coverage,face";
    for (Method* m : lab.methods())
        out << "," << m->name();
    out << ",err_group,err_left,err_right,err_center,worst,worst_base,worst_now\n";
    if (!o.examples.isEmpty())
        QDir().mkpath(o.examples);

    QFile cons_file(o.consistency_csv);
    std::optional<QTextStream> cons;
    if (!o.consistency_csv.isEmpty()) {
        if (!cons_file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            std::fprintf(stderr, "error: can't write %s\n", qPrintable(o.consistency_csv));
            return 1;
        }
        cons.emplace(&cons_file);
        *cons << "person,base,region,direction,texture,target,coverage,name,base_value,value,err";
        for (const auto& v : kFull)
            *cons << ",d_" << v.name;
        for (const auto& v : kCrop)
            *cons << ",d_" << v.name;
        *cons << ",d_vrange,d_vmean\n";
    }

    const char* directions[] = {"top", "bottom", "imgleft", "imgright"};
    std::int64_t clock = 0;  // the video-mode tracker's timestamps
    const char* textures[] = {"hand", "fabric", "flat"};

    for (const auto& [person, names] : files) {
        if (!o.persons.isEmpty() && !o.persons.contains(person))
            continue;
        std::map<QString, QImage> texture;
        if (names.contains("hand_mouth"))
            if (auto p = patch(lab, names.at("hand_mouth"), "hand"))
                texture["hand"] = *p;
        if (names.contains("beanie"))
            if (auto p = patch(lab, names.at("beanie"), "fabric"))
                texture["fabric"] = *p;
        QImage flat(8, 8, QImage::Format_RGB888);
        flat.fill(QColor(128, 128, 128));
        texture["flat"] = flat;

        if (names.contains("clean"))
            if (auto f = lab.track(QImage(names.at("clean")), &error))
                lab.ref.setReference(*f);

        for (const QString& base_name : o.bases) {
            if (!names.contains(base_name))
                continue;
            const QImage base = QImage(names.at(base_name)).convertToFormat(QImage::Format_RGB888);
            game_face::FaceFrame base_face;
            if (!lab.track(base, &error, &base_face) || !base_face.face_found) {
                std::fprintf(stderr, "%s/%s: no face, skipped\n", qPrintable(person), qPrintable(base_name));
                continue;
            }
            const auto base_shapes = shapes(base_face);
            const auto pts = sourcePoints(base_face, base.size());

            for (int region = 0; region < kRegionCount; ++region) {
                const auto pixels = buildRegion(region, pts, base.size()).pixels;
                if (pixels.empty())
                    continue;
                const QRectF bb = bounds(pixels);
                const double margin = 0.15 * std::max(bb.width(), bb.height());

                auto run = [&](const QImage& image, const char* dir, const char* tex, int target, double coverage,
                               const QString& example) {
                    game_face::FaceFrame face;
                    auto frame = lab.track(image, &error, &face);
                    auto save_example = [&] {
                        // The covered face, then the segmenter's face-skin
                        // confidence, with the region outlined.
                        QImage pair(kWorkSize * 2, kWorkSize, QImage::Format_RGB888);
                        pair.fill(Qt::black);
                        QPainter p(&pair);
                        p.drawImage(0, 0, frame->image);
                        p.drawImage(kWorkSize, 0, lab.seg->overlay());
                        p.setPen(QPen(Qt::red, 1.5));
                        p.setRenderHint(QPainter::Antialiasing);
                        for (int x : {0, kWorkSize}) {
                            p.save();
                            p.translate(x, 0);
                            p.drawPolygon(frame->regions[static_cast<std::size_t>(region)].outer);
                            p.restore();
                        }
                        p.end();
                        pair.save(example);
                    };
                    out << person << "," << base_name << "," << regionName(region).data() << "," << dir << ","
                        << tex << "," << target << "," << QString::number(coverage, 'f', 3) << ","
                        << (frame ? 1 : 0);
                    if (!frame) {
                        for (std::size_t m = 0; m < lab.methods().size(); ++m)
                            out << ",";
                        out << ",,,,,,,\n";
                        return;
                    }
                    for (Method* m : lab.methods()) {
                        out << ",";
                        if (!o.no_methods)
                            out << QString::number(m->score(*frame)[static_cast<std::size_t>(region)], 'f', 3);
                    }
                    if (!example.isEmpty() && !o.no_methods)
                        save_example();
                    const auto now = shapes(face);
                    if (cons) {
                        // The same image, perturbed: how far does each of the
                        // region's blendshapes move?
                        std::vector<std::optional<std::map<std::string, float>>> other;
                        auto track_shapes = [&](const QImage& img) -> std::optional<std::map<std::string, float>> {
                            auto vf = lab.tracker->detect(
                                {img.constBits(), img.width(), img.height(), static_cast<int>(img.bytesPerLine())}, 0);
                            if (!vf || !vf->face_found)
                                return std::nullopt;
                            return shapes(*vf);
                        };
                        for (const auto& v : kFull)
                            other.push_back(track_shapes(perturb(image, v)));
                        for (const auto& v : kCrop)
                            other.push_back(track_shapes(perturb(frame->image, v)));
                        const auto clip = noisyClip(lab, image, &clock);
                        for (const auto& [name, b0] : base_shapes) {
                            if (!inGroup(region, name) || !now.contains(name))
                                continue;
                            const double b = now.at(name);
                            *cons << person << "," << base_name << "," << regionName(region).data() << "," << dir
                                  << "," << tex << "," << target << "," << QString::number(coverage, 'f', 3) << ","
                                  << name.c_str() << "," << QString::number(b0, 'f', 3) << ","
                                  << QString::number(b, 'f', 3) << "," << QString::number(std::abs(b - b0), 'f', 3);
                            for (const auto& s : other) {
                                *cons << ",";
                                if (s && s->contains(name))
                                    *cons << QString::number(std::abs(s->at(name) - b), 'f', 3);
                            }
                            if (const auto c = clip.find(name); c != clip.end()) {
                                const double mid = (c->second.first + c->second.second) / 2;
                                *cons << "," << QString::number(c->second.second - c->second.first, 'f', 3) << ","
                                      << QString::number(std::abs(mid - b), 'f', 3);
                            } else {
                                *cons << ",,";
                            }
                            *cons << "\n";
                        }
                    }
                    double eg = 0, el = 0, er = 0, ec = 0;
                    std::string worst;
                    for (const auto& [name, b0] : base_shapes) {
                        if (!inGroup(region, name) || !now.contains(name))
                            continue;
                        const double d = std::abs(now.at(name) - b0);
                        if (d > eg) {
                            eg = d;
                            worst = name;
                        }
                        double& side = endsWith(name, "Left") ? el : endsWith(name, "Right") ? er : ec;
                        side = std::max(side, d);
                    }
                    out << "," << QString::number(eg, 'f', 3) << "," << QString::number(el, 'f', 3) << ","
                        << QString::number(er, 'f', 3) << "," << QString::number(ec, 'f', 3) << ","
                        << worst.c_str() << ","
                        << QString::number(worst.empty() ? 0 : base_shapes.at(worst), 'f', 3) << ","
                        << QString::number(worst.empty() ? 0 : now.at(worst), 'f', 3) << "\n";
                };

                run(base, "none", "none", 0, 0.0, QString());

                for (const char* dir : directions) {
                    // Pixels in the order the covering reaches them.
                    std::vector<double> coord;
                    coord.reserve(pixels.size());
                    for (const QPoint& p : pixels) {
                        if (std::strcmp(dir, "top") == 0)
                            coord.push_back(p.y());
                        else if (std::strcmp(dir, "bottom") == 0)
                            coord.push_back(-p.y());
                        else if (std::strcmp(dir, "imgleft") == 0)
                            coord.push_back(p.x());
                        else
                            coord.push_back(-p.x());
                    }
                    std::vector<double> sorted = coord;
                    std::ranges::sort(sorted);

                    for (int target = o.step; target <= 100; target += o.step) {
                        const std::size_t k = std::min(sorted.size(),
                            static_cast<std::size_t>(std::lround(target / 100.0 * double(sorted.size()))));
                        if (k == 0)
                            continue;
                        const double cut = sorted[k - 1];
                        std::size_t under = 0;
                        for (double c : coord)
                            under += c <= cut;
                        const double coverage = double(under) / double(coord.size());

                        QRectF rect;
                        if (std::strcmp(dir, "top") == 0)
                            rect = QRectF(QPointF(bb.left() - margin, bb.top() - margin), QPointF(bb.right() + margin, cut + 1));
                        else if (std::strcmp(dir, "bottom") == 0)
                            rect = QRectF(QPointF(bb.left() - margin, -cut), QPointF(bb.right() + margin, bb.bottom() + margin));
                        else if (std::strcmp(dir, "imgleft") == 0)
                            rect = QRectF(QPointF(bb.left() - margin, bb.top() - margin), QPointF(cut + 1, bb.bottom() + margin));
                        else
                            rect = QRectF(QPointF(-cut, bb.top() - margin), QPointF(bb.right() + margin, bb.bottom() + margin));

                        for (const char* tex : textures) {
                            if (!texture.contains(tex))
                                continue;
                            QImage covered = base.copy();
                            {
                                QPainter p(&covered);
                                p.setRenderHint(QPainter::SmoothPixmapTransform);
                                p.drawImage(rect, texture[tex]);
                            }
                            const bool example = !o.examples.isEmpty() && base_name == "smile" && target % 50 == 0;
                            run(covered, dir, tex, target, coverage,
                                example ? QStringLiteral("%1/%2_%3_%4_%5_%6_%7.jpg")
                                              .arg(o.examples, person, base_name,
                                                   QString::fromUtf8(regionName(region).data()),
                                                   QString::fromLatin1(dir), QString::fromLatin1(tex))
                                              .arg(target)
                                        : QString());
                        }
                    }
                }
                out.flush();
            }
            std::printf("%s/%s done\n", qPrintable(person), qPrintable(base_name));
            std::fflush(stdout);
        }
    }
    return 0;
}

} // namespace occlusion
