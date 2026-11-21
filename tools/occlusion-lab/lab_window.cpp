#include "lab_window.h"

#include <QApplication>
#include <QCamera>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QMediaCaptureSession>
#include <QMediaDevices>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVideoFrame>
#include <QVideoSink>

#include <cmath>

namespace occlusion {

// The face crop, darkened where the chosen overlay sees nothing visible, with
// the regions outlined: green visible, red covered by the chosen method;
// dashed when that disagrees with the labels.
class FaceView : public QWidget {
public:
    using QWidget::QWidget;

    const WorkFrame* frame = nullptr;
    QImage overlay;
    Scores scores{};
    double threshold = 0.5;
    const std::array<bool, kRegionCount>* truth = nullptr;

    QSize sizeHint() const override { return {640, 640}; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), palette().window());
        if (!frame) {
            p.drawText(rect(), Qt::AlignCenter, tr("No face"));
            return;
        }
        const int side = std::min(width(), height());
        p.translate((width() - side) / 2.0, (height() - side) / 2.0);
        p.scale(double(side) / kWorkSize, double(side) / kWorkSize);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);

        QImage shown = frame->image.copy();
        if (!overlay.isNull()) {
            for (int y = 0; y < shown.height(); ++y) {
                uchar* line = shown.scanLine(y);
                const uchar* o = overlay.constScanLine(y);
                for (int x = 0; x < shown.width(); ++x)
                    for (int c = 0; c < 3; ++c)
                        line[x * 3 + c] = static_cast<uchar>(line[x * 3 + c] * (0.25 + 0.75 * o[x] / 255.0));
            }
        }
        p.drawImage(0, 0, shown);

        for (int r = 0; r < kRegionCount; ++r) {
            const double v = scores[static_cast<std::size_t>(r)];
            QColor colour = Qt::gray;
            Qt::PenStyle style = Qt::SolidLine;
            if (!std::isnan(v)) {
                const bool covered = v < threshold;
                colour = covered ? Qt::red : Qt::green;
                if (truth && (*truth)[static_cast<std::size_t>(r)] != covered)
                    style = Qt::DashLine;
            }
            p.setPen(QPen(colour, 1.5, style));
            p.setBrush(Qt::NoBrush);
            const auto& region = frame->regions[static_cast<std::size_t>(r)];
            p.drawPolygon(region.outer);
            if (!region.inner.isEmpty())
                p.drawPolygon(region.inner);
        }
        p.setPen(QPen(QColor(255, 255, 0, 140), 1));
        for (const auto& c : cheekPolygons(frame->points))
            p.drawPolygon(c);
    }
};

LabWindow::LabWindow(Lab* lab, QString dataset)
    : lab_(lab), dataset_dir_(std::move(dataset))
{
    setWindowTitle(tr("occlusion-lab"));

    list_ = new QListWidget;
    view_ = new FaceView;

    auto* controls = new QWidget;
    auto* side = new QVBoxLayout(controls);

    auto* source = new QGroupBox(tr("Source"));
    auto* source_layout = new QVBoxLayout(source);
    auto* open = new QPushButton(tr("Open image…"));
    camera_choice_ = new QComboBox;
    for (const auto& device : QMediaDevices::videoInputs())
        camera_choice_->addItem(device.description(), QVariant::fromValue(device));
    auto* camera = new QPushButton(tr("Start camera"));
    auto* reference = new QPushButton(tr("Use this frame as the reference"));
    reference->setToolTip(tr("The reference method compares each region with this frame: "
                             "capture it with nothing covering the face."));
    source_layout->addWidget(open);
    source_layout->addWidget(camera_choice_);
    source_layout->addWidget(camera);
    source_layout->addWidget(reference);
    side->addWidget(source);

    auto* show = new QGroupBox(tr("Show"));
    auto* form = new QFormLayout(show);
    method_ = new QComboBox;
    overlay_ = new QComboBox;
    overlay_->addItem(tr("None"));
    for (Method* m : lab_->methods()) {
        method_->addItem(m->name());
        overlay_->addItem(m->name());
    }
    method_->setCurrentIndex(1);
    overlay_->setCurrentIndex(2);
    form->addRow(tr("Outlines from"), method_);
    form->addRow(tr("Overlay"), overlay_);
    for (Method* m : lab_->methods()) {
        auto* spin = new QDoubleSpinBox;
        spin->setRange(0, 1);
        spin->setSingleStep(0.05);
        spin->setDecimals(2);
        spin->setValue(m->defaultThreshold());
        connect(spin, &QDoubleSpinBox::valueChanged, this, &LabWindow::refresh);
        thresholds_.push_back(spin);
        form->addRow(tr("%1 threshold").arg(m->name()), spin);
    }
    side->addWidget(show);

    table_ = new QTableWidget(kRegionCount, 1 + static_cast<int>(lab_->methods().size()));
    QStringList headers{tr("label")};
    for (Method* m : lab_->methods())
        headers << m->name();
    table_->setHorizontalHeaderLabels(headers);
    for (int r = 0; r < kRegionCount; ++r)
        table_->setVerticalHeaderItem(r, new QTableWidgetItem(QString::fromUtf8(regionName(r).data(), static_cast<int>(regionName(r).size()))));
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    side->addWidget(table_);

    auto* bench = new QPushButton(tr("Run benchmark on the dataset"));
    side->addWidget(bench);
    status_ = new QLabel;
    status_->setWordWrap(true);
    side->addWidget(status_);
    side->addStretch();

    auto* split = new QSplitter;
    split->addWidget(list_);
    split->addWidget(view_);
    split->addWidget(controls);
    split->setStretchFactor(1, 1);
    setCentralWidget(split);
    resize(1280, 720);

    connect(list_, &QListWidget::currentRowChanged, this, &LabWindow::showSample);
    connect(open, &QPushButton::clicked, this, &LabWindow::openImage);
    connect(camera, &QPushButton::clicked, this, [this, camera] {
        toggleCamera();
        camera->setText(camera_ ? tr("Stop camera") : tr("Start camera"));
    });
    connect(reference, &QPushButton::clicked, this, &LabWindow::setReferenceFromCurrent);
    connect(bench, &QPushButton::clicked, this, &LabWindow::runBenchmark);
    connect(method_, &QComboBox::currentIndexChanged, this, &LabWindow::refresh);
    connect(overlay_, &QComboBox::currentIndexChanged, this, &LabWindow::refresh);

    loadDataset();
}

LabWindow::~LabWindow() = default;

void LabWindow::loadDataset()
{
    if (dataset_dir_.isEmpty())
        return;
    QString error;
    samples_ = occlusion::loadDataset(dataset_dir_, &error);
    if (!error.isEmpty())
        status_->setText(error);
    for (const Sample& s : samples_)
        list_->addItem(s.person + "/" + s.name);
}

void LabWindow::showSample(int row)
{
    if (row < 0 || row >= static_cast<int>(samples_.size()))
        return;
    const Sample& s = samples_[static_cast<std::size_t>(row)];
    if (!references_.contains(s.person)) {
        for (const Sample& c : samples_) {
            if (c.person == s.person && c.name == "clean") {
                QString error;
                if (auto f = lab_->track(QImage(c.path), &error))
                    references_.emplace(s.person, *f);
            }
        }
    }
    if (auto it = references_.find(s.person); it != references_.end())
        lab_->ref.setReference(it->second);
    process(QImage(s.path), &s.covered);
}

void LabWindow::openImage()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Open image"), {}, tr("Images (*.png *.jpg *.jpeg)"));
    if (!path.isEmpty())
        process(QImage(path), nullptr);
}

void LabWindow::toggleCamera()
{
    if (camera_) {
        camera_->stop();
        camera_.reset();
        session_.reset();
        sink_.reset();
        return;
    }
    if (camera_choice_->count() == 0) {
        status_->setText(tr("No camera found"));
        return;
    }
    camera_ = std::make_unique<QCamera>(camera_choice_->currentData().value<QCameraDevice>());
    session_ = std::make_unique<QMediaCaptureSession>();
    sink_ = std::make_unique<QVideoSink>();
    session_->setCamera(camera_.get());
    session_->setVideoSink(sink_.get());
    connect(sink_.get(), &QVideoSink::videoFrameChanged, this, &LabWindow::cameraFrame);
    camera_->start();
}

void LabWindow::cameraFrame(const QVideoFrame& video)
{
    if (busy_)
        return;
    busy_ = true;
    // Not mirrored: on a mirrored image the "left" landmarks land on the
    // subject's right.
    process(video.toImage(), nullptr, true);
    busy_ = false;
}

void LabWindow::setReferenceFromCurrent()
{
    if (!frame_) {
        status_->setText(tr("No face to use as the reference"));
        return;
    }
    lab_->ref.setReference(*frame_);
    status_->setText(tr("Reference set"));
}

void LabWindow::process(const QImage& image, const std::array<bool, kRegionCount>* truth, bool live)
{
    QString error;
    QElapsedTimer total;
    total.start();
    frame_ = lab_->track(image, &error);
    truth_ = truth ? std::optional(*truth) : std::nullopt;
    scores_.clear();
    overlays_.clear();
    QString timing;
    if (frame_ && live) {
        // Live: only the gate (the segmenter runs only when something
        // changed, about once a second otherwise). Its last judgement fills
        // the seg column; the others stay empty.
        if (!gate_) {
            gate_ = std::make_unique<OcclusionGate>(lab_->seg.get());
            live_clock_.start();
        }
        QElapsedTimer t;
        t.start();
        gate_->update(*frame_, live_clock_.elapsed());
        const double ms = double(t.nsecsElapsed()) / 1e6;
        for (Method* m : lab_->methods()) {
            Scores s;
            s.fill(kNoScore);
            if (m == lab_->seg.get())
                for (int r = 0; r < kRegionCount; ++r)
                    s[static_cast<std::size_t>(r)] = gate_->covered()[static_cast<std::size_t>(r)] ? 0.0 : 1.0;
            scores_.push_back(s);
            overlays_.push_back(m == lab_->seg.get() ? m->overlay() : QImage());
        }
        const double seconds = std::max(1.0, live_clock_.elapsed() / 1000.0);
        status_->setText(QStringLiteral("gate %1 ms%2, segmenter %3 runs/s; seg column: 0 covered, 1 visible")
                             .arg(ms, 0, 'f', 1)
                             .arg(gate_->judgedThisFrame() ? QStringLiteral(" (judged)") : QString())
                             .arg(gate_->judgements() / seconds, 0, 'f', 2));
    } else if (frame_) {
        for (Method* m : lab_->methods()) {
            QElapsedTimer t;
            t.start();
            scores_.push_back(m->score(*frame_));
            overlays_.push_back(m->overlay());
            timing += QStringLiteral("%1 %2 ms  ").arg(m->name()).arg(double(t.nsecsElapsed()) / 1e6, 0, 'f', 1);
        }
        status_->setText(timing + QStringLiteral("(total %1 ms)").arg(total.elapsed()));
    } else {
        status_->setText(error);
    }
    refresh();
}

void LabWindow::refresh()
{
    const int m = method_->currentIndex();
    const int o = overlay_->currentIndex() - 1;
    view_->frame = frame_ ? &*frame_ : nullptr;
    view_->truth = truth_ ? &*truth_ : nullptr;
    view_->scores.fill(kNoScore);
    view_->overlay = {};
    if (frame_ && m >= 0 && m < static_cast<int>(scores_.size())) {
        view_->scores = scores_[static_cast<std::size_t>(m)];
        view_->threshold = thresholds_[static_cast<std::size_t>(m)]->value();
    }
    if (frame_ && o >= 0 && o < static_cast<int>(overlays_.size()))
        view_->overlay = overlays_[static_cast<std::size_t>(o)];
    view_->update();

    for (int r = 0; r < kRegionCount; ++r) {
        auto* label = new QTableWidgetItem(truth_ ? ((*truth_)[static_cast<std::size_t>(r)] ? tr("covered") : tr("visible")) : QString());
        table_->setItem(r, 0, label);
        for (std::size_t k = 0; k < thresholds_.size(); ++k) {
            const double v = k < scores_.size() ? scores_[k][static_cast<std::size_t>(r)] : kNoScore;
            auto* item = new QTableWidgetItem(std::isnan(v) ? QStringLiteral("–") : QString::number(v, 'f', 2));
            if (!std::isnan(v)) {
                const bool covered = v < thresholds_[k]->value();
                item->setForeground(covered ? QColor(220, 60, 60) : QColor(40, 170, 80));
                if (truth_ && (*truth_)[static_cast<std::size_t>(r)] != covered) {
                    QFont f = item->font();
                    f.setBold(true);
                    f.setUnderline(true);
                    item->setFont(f);
                }
            }
            table_->setItem(r, static_cast<int>(k) + 1, item);
        }
    }
}

void LabWindow::runBenchmark()
{
    if (samples_.empty()) {
        status_->setText(tr("No dataset loaded (start with --dataset <folder>)"));
        return;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const BenchResult result = runBench(*lab_, samples_, [this](int done, int total) {
        status_->setText(tr("Benchmark: %1 of %2").arg(done).arg(total));
        QApplication::processEvents();
    });
    QApplication::restoreOverrideCursor();
    for (std::size_t m = 0; m < result.best_thresholds.size() && m < thresholds_.size(); ++m)
        thresholds_[m]->setValue(result.best_thresholds[m]);
    references_.clear();
    showSample(list_->currentRow());

    auto* dialog = new QDialog(this);
    dialog->setWindowTitle(tr("Benchmark"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    auto* layout = new QVBoxLayout(dialog);
    auto* text = new QPlainTextEdit(result.report);
    text->setReadOnly(true);
    text->setFont(QFont("Consolas"));
    layout->addWidget(text);
    dialog->resize(900, 600);
    dialog->show();
}

} // namespace occlusion
