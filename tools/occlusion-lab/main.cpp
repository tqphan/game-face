// occlusion-lab: compares ways to tell which face regions are covered
// (by a hat, hair, a hand, a mask, sunglasses, anything), so the blendshapes
// of a covered region can be zeroed. Experimental; not part of the app.
//
//   occlusion-lab [--dataset <dir>]           GUI: dataset images, any image, or the webcam
//   occlusion-lab --dataset <dir> --bench [--annotate <dir>]
//                                             scores every labelled image with every method
//                                             and prints AUC, best thresholds and mistakes

#include "lab.h"
#include "lab_window.h"
#include "clips.h"
#include "sweep.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QElapsedTimer>

#include <functional>

#include <cstdio>

int main(int argc, char** argv)
{
    // The bench needs no window; QGuiApplication still lets QPainter draw text.
    bool bench = false;
    for (int i = 1; i < argc; ++i)
        bench = bench || QByteArray(argv[i]) == "--bench" || QByteArray(argv[i]) == "--sweep"
                || QByteArray(argv[i]) == "--timing" || QByteArray(argv[i]) == "--dump"
                || QByteArray(argv[i]) == "--clips";
    std::unique_ptr<QCoreApplication> app;
    if (bench)
        app = std::make_unique<QGuiApplication>(argc, argv);
    else
        app = std::make_unique<QApplication>(argc, argv);
    QCoreApplication::setApplicationName("occlusion-lab");

    QCommandLineParser parser;
    parser.setApplicationDescription("Compares face occlusion detection methods.");
    parser.addHelpOption();
    parser.addOptions({
        {"dataset", "Labelled images: <dir>/<person>/<name>.png and <dir>/labels.json.", "dir"},
        {"bench", "Score the dataset and print the results (no window)."},
        {"annotate", "With --bench: write an annotated image per sample here.", "dir"},
        {"sweep", "Cover regions by known fractions; write a row per covered image to <csv>.", "csv"},
        {"person", "With --sweep: only these people (comma separated).", "names"},
        {"bases", "With --sweep: uncovered images to start from (default clean,smile,surprised,eyes_closed).", "names"},
        {"step", "With --sweep: coverage step in percent (default 10).", "percent", "10"},
        {"examples", "With --sweep: save some covered images here.", "dir"},
        {"no-methods", "With --sweep: don't run the occlusion methods."},
        {"timing", "Time each step per frame on the first dataset image (no window)."},
        {"clips", "Play simulated clips through the occlusion gate and report (no window)."},
        {"frames-per-image", "With --clips: frames each image is held (default 30).", "n", "30"},
        {"dump", "Write every dataset image's blendshapes and method scores to <csv> (no window).", "csv"},
        {"consistency", "With --sweep: write per-blendshape errors and self-consistency to <csv>.", "csv"},
        {"library", "Path to libmediapipe (default: next to this program).", "path"},
        {"model", "Path to face_landmarker.task (default: next to this program).", "path"},
        {"seg-model", "Path to selfie_multiclass_256x256.tflite (default: next to this program).", "path"},
    });
    parser.process(*app);

    QString error;
    auto lab = occlusion::Lab::create(&error, parser.value("library"), parser.value("model"), parser.value("seg-model"));
    if (!lab) {
        std::fprintf(stderr, "error: %s\n", qPrintable(error));
        return 1;
    }

    if (parser.isSet("timing")) {
        // Per-frame costs on one dataset image, averaged over 40 runs after 5
        // warm-up runs.
        const auto samples = occlusion::loadDataset(parser.value("dataset"), &error);
        if (samples.empty())
            return 1;
        const QImage full = QImage(samples.front().path).convertToFormat(QImage::Format_RGB888);
        auto frame = lab->track(full, &error);
        if (!frame)
            return 1;
        auto time = [](const char* what, const std::function<void()>& f) {
            for (int i = 0; i < 5; ++i)
                f();
            QElapsedTimer t;
            t.start();
            for (int i = 0; i < 40; ++i)
                f();
            std::printf("%-44s %7.2f ms\n", what, double(t.nsecsElapsed()) / 1e6 / 40);
        };
        auto view = [](const QImage& i) {
            return game_face::RgbImageView{i.constBits(), i.width(), i.height(), static_cast<int>(i.bytesPerLine())};
        };
        std::printf("frame %dx%d\n", full.width(), full.height());
        time("landmarker, image mode, full frame", [&] { (void)lab->tracker->detect(view(full), 0); });
        std::int64_t ts = 0;
        time("landmarker, video mode, full frame", [&] { (void)lab->video_tracker->detect(view(full), ts += 33); });
        time("landmarker, image mode, 320x320 face crop", [&] { (void)lab->tracker->detect(view(frame->image), 0); });
        const occlusion::Perturbation rot{"rot", 5, 0, 0};
        time("perturb the 320x320 crop", [&] { (void)occlusion::perturb(frame->image, rot); });
        time("make the work frame (crop, regions)", [&] {
            game_face::FaceFrame f;
            QString e;
            (void)lab->track(full, &e, &f);
        });
        time("seg method (segmenter on the crop)", [&] { (void)lab->seg->score(*frame); });
        time("cons method (4 perturbed crops)", [&] { (void)lab->cons->score(*frame); });
        time("skin method", [&] { (void)lab->skin.score(*frame); });
        return 0;
    }

    if (parser.isSet("clips"))
        return occlusion::runClips(*lab, parser.value("dataset"), {}, std::max(4, parser.value("frames-per-image").toInt()));

    if (parser.isSet("dump")) {
        // Every dataset image's blendshapes and every method's region scores.
        const auto samples = occlusion::loadDataset(parser.value("dataset"), &error);
        QFile file(parser.value("dump"));
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return 1;
        QTextStream out(&file);
        out << "person,name,kind,key,value\n";
        for (const auto& s : samples) {
            auto frame = lab->track(QImage(s.path), &error);
            if (!frame)
                continue;
            for (const auto& [name, v] : frame->blendshapes)
                out << s.person << "," << s.name << ",blendshape," << name.c_str() << "," << v << "\n";
            for (occlusion::Method* m : lab->methods()) {
                if (m == &lab->ref)
                    continue;
                const auto sc = m->score(*frame);
                for (int r = 0; r < occlusion::kRegionCount; ++r)
                    out << s.person << "," << s.name << "," << m->name() << ","
                        << occlusion::regionName(r).data() << "," << sc[static_cast<std::size_t>(r)] << "\n";
            }
            if (lab->cons)
                for (const auto& [name, v] : lab->cons->changes())
                    out << s.person << "," << s.name << ",change," << name.c_str() << "," << v << "\n";
        }
        return 0;
    }

    if (parser.isSet("sweep")) {
        occlusion::SweepOptions o;
        o.dataset = parser.value("dataset");
        o.csv = parser.value("sweep");
        if (parser.isSet("person"))
            o.persons = parser.value("person").split(',');
        if (parser.isSet("bases"))
            o.bases = parser.value("bases").split(',');
        o.step = std::max(1, parser.value("step").toInt());
        o.examples = parser.value("examples");
        o.no_methods = parser.isSet("no-methods");
        o.consistency_csv = parser.value("consistency");
        return occlusion::runSweep(*lab, o);
    }

    if (bench) {
        const auto samples = occlusion::loadDataset(parser.value("dataset"), &error);
        if (!error.isEmpty())
            std::fprintf(stderr, "%s", qPrintable(error));
        if (samples.empty())
            return 1;
        const auto result = occlusion::runBench(*lab, samples);
        std::printf("%s", qPrintable(result.report));
        if (parser.isSet("annotate")) {
            const QDir out(parser.value("annotate"));
            QDir().mkpath(out.path());
            for (const auto& s : result.samples)
                occlusion::annotate(s, result.methods, result.best_thresholds)
                    .save(out.filePath(s.sample.person + "_" + s.sample.name + ".png"));
        }
        return 0;
    }

    occlusion::LabWindow window(lab.get(), parser.value("dataset"));
    window.show();
    return app->exec();
}
