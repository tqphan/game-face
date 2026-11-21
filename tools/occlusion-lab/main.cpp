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
#include "sweep.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>

#include <cstdio>

int main(int argc, char** argv)
{
    // The bench needs no window; QGuiApplication still lets QPainter draw text.
    bool bench = false;
    for (int i = 1; i < argc; ++i)
        bench = bench || QByteArray(argv[i]) == "--bench" || QByteArray(argv[i]) == "--sweep";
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
