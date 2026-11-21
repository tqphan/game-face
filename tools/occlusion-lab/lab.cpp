#include "lab.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QTextStream>

#include <algorithm>
#include <cmath>

namespace occlusion {

namespace {

QString besideProgram(const QString& name)
{
    return QCoreApplication::applicationDirPath() + "/" + name;
}

QString libraryName()
{
#if defined(Q_OS_WIN)
    return QStringLiteral("libmediapipe.dll");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("libmediapipe.dylib");
#else
    return QStringLiteral("libmediapipe.so");
#endif
}

} // namespace

std::unique_ptr<Lab> Lab::create(QString* error, const QString& library, const QString& face_model,
                                 const QString& seg_model)
{
    auto lab = std::make_unique<Lab>();
    const QString lib = library.isEmpty() ? besideProgram(libraryName()) : library;

    game_face::FaceTrackerOptions options;
    options.library_path = lib.toStdWString();
    options.model_path = (face_model.isEmpty() ? besideProgram("face_landmarker.task") : face_model).toStdWString();
    options.mode = game_face::FaceTrackerOptions::Mode::Image;
    auto tracker = game_face::FaceTracker::create(options);
    if (!tracker) {
        *error = QString::fromStdString(tracker.error().message);
        return nullptr;
    }
    lab->tracker = std::move(*tracker);
    options.mode = game_face::FaceTrackerOptions::Mode::Video;
    auto video = game_face::FaceTracker::create(options);
    if (!video) {
        *error = QString::fromStdString(video.error().message);
        return nullptr;
    }
    lab->video_tracker = std::move(*video);
    lab->cons = std::make_unique<ConsistencyMethod>(
        lab->tracker.get(), std::vector<Perturbation>{{"rot_plus", 5, 0, 0}, {"rot_minus", -5, 0, 0},
                                                      {"shift", 0, 0.03, 0}, {"zoom", 0, 0, 0.04}});
    // (Sweep names for these: rot5p, rot5m, shift3, zoom4.)

    lab->segmenter = Segmenter::create(
        lib, seg_model.isEmpty() ? besideProgram("selfie_multiclass_256x256.tflite") : seg_model, error);
    if (!lab->segmenter)
        return nullptr;
    lab->seg = std::make_unique<SegmenterMethod>(lab->segmenter.get());
    return lab;
}

std::optional<WorkFrame> Lab::track(const QImage& image, QString* error, game_face::FaceFrame* face_out)
{
    const QImage rgb = image.convertToFormat(QImage::Format_RGB888);
    auto face = tracker->detect({rgb.constBits(), rgb.width(), rgb.height(), static_cast<int>(rgb.bytesPerLine())}, 0);
    if (!face) {
        *error = QString::fromStdString(face.error().message);
        return std::nullopt;
    }
    if (face_out)
        *face_out = *face;
    auto frame = makeWorkFrame(rgb, *face);
    if (!frame)
        *error = QStringLiteral("no face");
    return frame;
}

// ------------------------------------------------------------------ dataset

std::vector<Sample> loadDataset(const QString& dir, QString* error)
{
    std::vector<Sample> out;
    QFile file(dir + "/labels.json");
    if (!file.open(QIODevice::ReadOnly)) {
        *error = "no labels.json in " + dir;
        return out;
    }
    QJsonParseError parse{};
    const QJsonObject labels = QJsonDocument::fromJson(file.readAll(), &parse).object();
    if (parse.error != QJsonParseError::NoError) {
        *error = "labels.json: " + parse.errorString();
        return out;
    }
    const QJsonObject defaults = labels.value("default").toObject();

    const QDir root(dir);
    for (const QString& person : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QDir pdir(root.filePath(person));
        for (const QFileInfo& fi : pdir.entryInfoList({"*.png", "*.jpg", "*.jpeg"}, QDir::Files, QDir::Name)) {
            Sample s;
            s.person = person;
            s.name = fi.completeBaseName();
            s.path = fi.absoluteFilePath();
            const QString key = person + "/" + s.name;
            QJsonValue v = labels.value(key);
            if (v.isUndefined())
                v = defaults.value(s.name);
            QJsonArray covered, unsure;
            if (v.isArray()) {
                covered = v.toArray();
            } else if (v.isObject()) {
                covered = v.toObject().value("covered").toArray();
                unsure = v.toObject().value("unsure").toArray();
            } else {
                *error += QStringLiteral("unlabelled, skipped: %1\n").arg(key);
                continue;
            }
            auto mark = [&](const QJsonArray& names, std::array<bool, kRegionCount>& into) {
                for (const QJsonValue& r : names) {
                    const int region = regionFromName(r.toString().toStdString());
                    if (region < 0)
                        *error += QStringLiteral("%1: unknown region %2\n").arg(key, r.toString());
                    else
                        into[static_cast<std::size_t>(region)] = true;
                }
            };
            mark(covered, s.covered);
            mark(unsure, s.unsure);
            out.push_back(s);
        }
    }
    return out;
}

// ------------------------------------------------------------------ bench

namespace {

struct Point {
    double score;
    bool covered;
};

// Probability that a visible region scores above a covered one.
double auc(const std::vector<Point>& pts)
{
    double wins = 0;
    long long pairs = 0;
    for (const auto& v : pts) {
        if (v.covered)
            continue;
        for (const auto& c : pts) {
            if (!c.covered)
                continue;
            wins += v.score > c.score ? 1.0 : (v.score == c.score ? 0.5 : 0.0);
            ++pairs;
        }
    }
    return pairs ? wins / double(pairs) : std::nan("");
}

struct Threshold {
    double value = 0.5;
    double balanced = 0;
    int caught = 0, covered = 0, kept = 0, visible = 0;
};

Threshold bestThreshold(const std::vector<Point>& pts)
{
    std::vector<double> s;
    for (const auto& p : pts)
        s.push_back(p.score);
    std::ranges::sort(s);
    std::vector<double> candidates{0.0, 1.01};
    for (std::size_t i = 0; i + 1 < s.size(); ++i)
        candidates.push_back((s[i] + s[i + 1]) / 2);
    Threshold best;
    best.balanced = -1;
    for (double t : candidates) {
        Threshold r;
        r.value = t;
        for (const auto& p : pts) {
            if (p.covered) {
                ++r.covered;
                r.caught += p.score < t;
            } else {
                ++r.visible;
                r.kept += p.score >= t;
            }
        }
        r.balanced = 0.5 * (r.covered ? double(r.caught) / r.covered : 1.0)
                   + 0.5 * (r.visible ? double(r.kept) / r.visible : 1.0);
        if (r.balanced > best.balanced)
            best = r;
    }
    return best;
}

} // namespace

BenchResult runBench(Lab& lab, const std::vector<Sample>& samples,
                     const std::function<void(int, int)>& progress)
{
    BenchResult result;
    const auto methods = lab.methods();
    for (Method* m : methods)
        result.methods.push_back(m->name());

    // References: each person's clean image.
    std::map<QString, WorkFrame> references;
    for (const Sample& s : samples) {
        if (s.name != "clean")
            continue;
        QString error;
        if (auto f = lab.track(QImage(s.path), &error))
            references.emplace(s.person, *f);
    }

    int done = 0;
    for (const Sample& s : samples) {
        ScoredSample out;
        out.sample = s;
        QString error;
        out.frame = lab.track(QImage(s.path), &error);
        if (out.frame) {
            const auto ref = references.find(s.person);
            for (Method* m : methods) {
                Scores sc;
                sc.fill(kNoScore);
                QElapsedTimer t;
                t.start();
                if (m == &lab.ref) {
                    // The clean image is the reference: comparing it with
                    // itself says nothing.
                    if (ref != references.end() && s.name != "clean") {
                        lab.ref.setReference(ref->second);
                        sc = m->score(*out.frame);
                    }
                } else {
                    sc = m->score(*out.frame);
                }
                out.ms.push_back(double(t.nsecsElapsed()) / 1e6);
                out.scores.push_back(sc);
                out.overlays.push_back(m->overlay());
            }
        }
        result.samples.push_back(std::move(out));
        if (progress)
            progress(++done, static_cast<int>(samples.size()));
    }

    // ---- report
    QString text;
    QTextStream ts(&text);
    ts.setRealNumberNotation(QTextStream::FixedNotation);
    ts.setRealNumberPrecision(2);

    int faces = 0;
    for (const auto& s : result.samples) {
        if (s.frame)
            ++faces;
        else
            ts << "no face: " << s.sample.person << "/" << s.sample.name << "\n";
    }
    ts << faces << " of " << result.samples.size() << " images tracked\n\n";

    for (std::size_t m = 0; m < methods.size(); ++m) {
        std::vector<Point> all;
        std::array<std::vector<Point>, kRegionCount> per;
        double ms = 0;
        int timed = 0;
        for (const auto& s : result.samples) {
            if (!s.frame)
                continue;
            ms += s.ms[m];
            ++timed;
            for (int r = 0; r < kRegionCount; ++r) {
                const double v = s.scores[m][static_cast<std::size_t>(r)];
                if (std::isnan(v) || s.sample.unsure[static_cast<std::size_t>(r)])
                    continue;
                const Point p{v, s.sample.covered[static_cast<std::size_t>(r)]};
                all.push_back(p);
                per[static_cast<std::size_t>(r)].push_back(p);
            }
        }
        const Threshold best = bestThreshold(all);
        result.best_thresholds.push_back(best.value);

        ts << "== " << methods[m]->name() << "  AUC " << auc(all)
           << "  best threshold " << best.value << ": covered caught " << best.caught << "/" << best.covered
           << ", visible kept " << best.kept << "/" << best.visible
           << " (balanced " << best.balanced << ")  " << (timed ? ms / timed : 0.0) << " ms/frame\n";
        ts << "   AUC by region:";
        for (int r = 0; r < kRegionCount; ++r)
            ts << "  " << QString::fromUtf8(regionName(r).data(), static_cast<int>(regionName(r).size()))
               << " " << auc(per[static_cast<std::size_t>(r)]);
        // The gap a threshold has to fit in: the highest covered score and
        // the lowest visible one, per region.
        ts << "\n   highest covered / lowest visible:";
        for (int r = 0; r < kRegionCount; ++r) {
            double hi = -1, lo = 2;
            for (const Point& p : per[static_cast<std::size_t>(r)])
                (p.covered ? hi : lo) = p.covered ? std::max(hi, p.score) : std::min(lo, p.score);
            ts << "  " << QString::fromUtf8(regionName(r).data(), static_cast<int>(regionName(r).size()))
               << " " << hi << "/" << lo;
        }
        ts << "\n   wrong at the best threshold:\n";
        for (const auto& s : result.samples) {
            if (!s.frame)
                continue;
            for (int r = 0; r < kRegionCount; ++r) {
                const double v = s.scores[m][static_cast<std::size_t>(r)];
                const bool covered = s.sample.covered[static_cast<std::size_t>(r)];
                if (std::isnan(v) || s.sample.unsure[static_cast<std::size_t>(r)] || (v < best.value) == covered)
                    continue;
                ts << "     " << s.sample.person << "/" << s.sample.name << " "
                   << QString::fromUtf8(regionName(r).data(), static_cast<int>(regionName(r).size())) << " " << v
                   << (covered ? "  (covered, called visible)\n" : "  (visible, called covered)\n");
            }
        }
        ts << "\n";
    }
    ts.flush();
    result.report = text;
    return result;
}

QImage annotate(const ScoredSample& s, const std::vector<QString>& methods, const std::vector<double>& thresholds)
{
    const int panels = 1 + static_cast<int>(methods.size());
    QImage out(kWorkSize * panels, kWorkSize + 24, QImage::Format_RGB888);
    out.fill(Qt::black);
    if (!s.frame)
        return out;
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    auto outlines = [&](int x0, const std::function<QColor(int)>& colour) {
        p.save();
        p.translate(x0, 0);
        for (int r = 0; r < kRegionCount; ++r) {
            p.setPen(QPen(colour(r), 2));
            p.setBrush(Qt::NoBrush);
            p.drawPolygon(s.frame->regions[static_cast<std::size_t>(r)].outer);
            if (!s.frame->regions[static_cast<std::size_t>(r)].inner.isEmpty())
                p.drawPolygon(s.frame->regions[static_cast<std::size_t>(r)].inner);
        }
        p.restore();
    };
    p.drawImage(0, 0, s.frame->image);
    p.setPen(QPen(QColor(255, 255, 0, 160), 1));
    for (const auto& c : cheekPolygons(s.frame->points))
        p.drawPolygon(c);
    outlines(0, [&](int r) { return s.sample.covered[static_cast<std::size_t>(r)] ? Qt::red : Qt::green; });
    p.setPen(Qt::white);
    p.drawText(4, kWorkSize + 16, "labels: " + s.sample.person + "/" + s.sample.name);

    for (std::size_t m = 0; m < methods.size() && m < s.overlays.size(); ++m) {
        const int x0 = kWorkSize * static_cast<int>(m + 1);
        if (!s.overlays[m].isNull()) {
            // The photo, darkened where the method sees nothing visible.
            QImage tinted = s.frame->image.copy();
            for (int y = 0; y < tinted.height(); ++y) {
                uchar* line = tinted.scanLine(y);
                const uchar* o = s.overlays[m].constScanLine(y);
                for (int x = 0; x < tinted.width(); ++x)
                    for (int c = 0; c < 3; ++c)
                        line[x * 3 + c] = static_cast<uchar>(line[x * 3 + c] * (0.25 + 0.75 * o[x] / 255.0));
            }
            p.drawImage(x0, 0, tinted);
        }
        outlines(x0, [&](int r) {
            const double v = s.scores[m][static_cast<std::size_t>(r)];
            if (std::isnan(v))
                return QColor(Qt::gray);
            const bool called = v < thresholds[m];
            const bool truth = s.sample.covered[static_cast<std::size_t>(r)];
            return called == truth ? (called ? QColor(Qt::red) : QColor(Qt::green)) : QColor(Qt::magenta);
        });
        QString line = methods[m] + ":";
        for (int r = 0; r < kRegionCount; ++r) {
            const double v = s.scores[m][static_cast<std::size_t>(r)];
            line += std::isnan(v) ? QStringLiteral(" -") : QStringLiteral(" %1").arg(v, 0, 'f', 2);
        }
        p.setPen(Qt::white);
        p.drawText(x0 + 4, kWorkSize + 16, line);
    }
    return out;
}

} // namespace occlusion
