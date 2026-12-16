// The tracking worker's covered-face detection (input simulation off), on
// occlusion-lab's labelled photos: AI-generated webcam-style pictures of four
// made-up people, uncovered and covered (tools/occlusion-lab/dataset).

#include "tracking_worker.h"

#include <game_face/core/blendshapes.h>
#include <game_face/core/occlusion.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QImage>
#include <QTest>

#include <filesystem>

using game_face::FaceRegion;
using game_face::RegionFlags;

namespace {

#if defined(Q_OS_WIN)
constexpr const char* kLibrary = "libmediapipe.dll";
#elif defined(Q_OS_MACOS)
constexpr const char* kLibrary = "libmediapipe.dylib";
#else
constexpr const char* kLibrary = "libmediapipe.so";
#endif

TrackerConfig config(bool synchronous = true, const QString& segmenter = "selfie_multiclass_256x256.tflite")
{
    const QString dir = QCoreApplication::applicationDirPath();
    TrackerConfig c;
    c.library_path = std::filesystem::path((dir + "/" + kLibrary).toStdU16String());
    c.model_path = std::filesystem::path((dir + "/face_landmarker.task").toStdU16String());
    c.segmenter_model_path = std::filesystem::path((dir + "/" + segmenter).toStdU16String());
    c.occlusion_synchronous = synchronous;
    return c;
}

QImage photo(const QString& person, const QString& name)
{
    const QString path = QStringLiteral(GAME_FACE_OCCLUSION_DATASET "/%1/%2.jpg").arg(person, name);
    QImage image(path);
    if (image.isNull())
        qFatal("missing %s", qPrintable(path));
    return image.convertToFormat(QImage::Format_RGB888);
}

RegionFlags only(std::initializer_list<FaceRegion> regions)
{
    RegionFlags f{};
    for (FaceRegion r : regions)
        f[static_cast<std::size_t>(r)] = true;
    return f;
}

double score(const FrameResult& r, std::string_view blendshape)
{
    return r.scores[*game_face::blendshapeIndex(blendshape)];
}

QByteArray describe(const RegionFlags& f)
{
    QByteArray s;
    for (std::size_t i = 0; i < f.size(); ++i)
        if (f[i])
            s += QByteArray(game_face::faceRegionName(static_cast<FaceRegion>(i)).data()) + ' ';
    return s.isEmpty() ? QByteArray("none") : s;
}

// Runs a worker on `person`'s clean photo, then `name` from t = 1000 ms (so
// the gate judges it), and returns the last frame's result.
struct Session {
    TrackingWorker worker;
    std::vector<FrameResult> frames;
    std::vector<QString> errors;
    double t = 0;

    explicit Session(const TrackerConfig& c = config())
    {
        worker.onFrame = [this](FrameResult r) { frames.push_back(std::move(r)); };
        worker.onError = [this](QString e) { errors.push_back(e); };
        const QString error = worker.start(c);
        if (!error.isEmpty())
            qFatal("start: %s", qPrintable(error));
        worker.setOcclusionDetection(true);
    }

    const FrameResult& show(const QImage& image, int frames_count = 3)
    {
        for (int i = 0; i < frames_count; ++i) {
            worker.process(image, t);
            t += 33;
        }
        return frames.back();
    }

    const FrameResult& after(const QString& person, const QString& name)
    {
        show(photo(person, "clean"));
        t = std::max(t, 1000.0) + 1000;  // past the gate's heartbeat
        return show(photo(person, name));
    }
};

} // namespace

class TestOcclusionWorker : public QObject {
    Q_OBJECT

private slots:
    void cleanFacesAreVisible_data()
    {
        QTest::addColumn<QString>("person");
        for (const char* p : {"p1", "p2", "p3", "p4"})
            QTest::newRow(p) << QString(p);
    }
    void cleanFacesAreVisible()
    {
        QFETCH(QString, person);
        Session s;
        const FrameResult& r = s.show(photo(person, "clean"));
        QVERIFY(r.face_found);
        QVERIFY2(r.covered == RegionFlags{}, describe(r.covered));
        QVERIFY(s.errors.empty());
    }

    void coveredPartsReadZero_data()
    {
        QTest::addColumn<QString>("person");
        QTest::addColumn<QString>("name");
        QTest::addColumn<RegionFlags>("expected");
        QTest::addColumn<QString>("zeroed");  // a blendshape that must read 0
        for (const char* p : {"p1", "p2", "p3", "p4"}) {
            QTest::addRow("%s beanie", p) << QString(p) << "beanie"
                                          << only({FaceRegion::BrowLeft, FaceRegion::BrowRight}) << "browInnerUp";
            QTest::addRow("%s hand_mouth", p) << QString(p) << "hand_mouth" << only({FaceRegion::Mouth}) << "jawOpen";
            QTest::addRow("%s mask", p) << QString(p) << "mask" << only({FaceRegion::Mouth}) << "mouthPucker";
            QTest::addRow("%s sunglasses", p) << QString(p) << "sunglasses"
                                              << only({FaceRegion::EyeLeft, FaceRegion::EyeRight}) << "eyeBlinkLeft";
            QTest::addRow("%s chin_fist", p) << QString(p) << "chin_fist" << only({FaceRegion::Mouth})
                                             << "mouthShrugLower";
        }
    }
    void coveredPartsReadZero()
    {
        QFETCH(QString, person);
        QFETCH(QString, name);
        QFETCH(RegionFlags, expected);
        QFETCH(QString, zeroed);
        Session s;
        const FrameResult& r = s.after(person, name);
        QVERIFY(r.face_found);
        QVERIFY2(r.covered == expected, describe(r.covered));
        QCOMPARE(score(r, zeroed.toStdString()), 0.0);
        // signal_values (what bindings see) match the scores.
        QCOMPARE(r.signal_values[*game_face::blendshapeIndex(zeroed.toStdString())], 0.0);
    }

    void expressionsStayVisible_data()
    {
        QTest::addColumn<QString>("person");
        QTest::addColumn<QString>("name");
        for (const char* p : {"p1", "p2", "p3", "p4"})
            for (const char* n : {"smile", "surprised", "eyes_closed", "turned", "dim", "glasses"})
                QTest::addRow("%s %s", p, n) << QString(p) << QString(n);
    }
    void expressionsStayVisible()
    {
        QFETCH(QString, person);
        QFETCH(QString, name);
        Session s;
        const FrameResult& r = s.after(person, name);
        QVERIFY(r.face_found);
        QVERIFY2(r.covered == RegionFlags{}, describe(r.covered));
        if (name == "smile")
            QVERIFY(score(r, "mouthSmileLeft") > 30);
        if (name == "eyes_closed")
            QVERIFY(score(r, "eyeBlinkLeft") > 30);
    }

    void offMeansUntouched()
    {
        Session s;
        s.worker.setOcclusionDetection(false);
        const FrameResult& r = s.after("p1", "beanie");
        QVERIFY(r.covered == RegionFlags{});
        // MediaPipe's own guess comes through.
        QVERIFY(score(r, "browInnerUp") > 0 || score(r, "browDownLeft") > 0 || score(r, "browOuterUpLeft") > 0);
    }

    void judgedOnItsOwnThread()
    {
        Session s(config(false));
        s.show(photo("p2", "clean"));
        const QImage covered = photo("p2", "hand_mouth");
        // The verdict arrives a few frames later.
        for (int i = 0; i < 200 && !s.frames.back().covered[static_cast<std::size_t>(FaceRegion::Mouth)]; ++i) {
            s.show(covered, 1);
            QTest::qWait(10);
        }
        QCOMPARE(s.frames.back().covered, only({FaceRegion::Mouth}));
        QCOMPARE(score(s.frames.back(), "jawOpen"), 0.0);

        // And back: once uncovered, visible again.
        const QImage clean = photo("p2", "clean");
        for (int i = 0; i < 200 && s.frames.back().covered != RegionFlags{}; ++i) {
            s.show(clean, 1);
            QTest::qWait(10);
        }
        QVERIFY(s.frames.back().covered == RegionFlags{});
    }

    // What detection adds to a frame, on the worker's thread (the segmenter
    // runs on its own); printed, not checked, since machines differ.
    void perFrameCost()
    {
        const QImage clean = photo("p1", "clean");
        auto average = [&](bool on) {
            Session s(config(false));
            s.worker.setOcclusionDetection(on);
            s.show(clean, 10);  // warm up
            QElapsedTimer timer;
            timer.start();
            s.show(clean, 60);
            return double(timer.nsecsElapsed()) / 1e6 / 60;
        };
        const double off = average(false);
        const double on = average(true);
        qInfo("per frame: %.2f ms with detection off, %.2f ms on (+%.2f ms)", off, on, on - off);
    }

    void missingModelKeepsTracking()
    {
        Session s(config(true, "no-such-model.tflite"));
        QCOMPARE(s.errors.size(), std::size_t(1));
        QVERIFY(s.errors[0].contains("won't be detected"));
        const FrameResult& r = s.show(photo("p1", "beanie"));
        QVERIFY(r.face_found);
        QVERIFY(r.covered == RegionFlags{});
    }
};

QTEST_GUILESS_MAIN(TestOcclusionWorker)
#include "tst_occlusion_worker.moc"
