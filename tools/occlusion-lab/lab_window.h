#pragma once

#include "gate.h"
#include "lab.h"

#include <QElapsedTimer>
#include <QMainWindow>

#include <map>
#include <memory>

class QCamera;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QMediaCaptureSession;
class QTableWidget;
class QVideoFrame;
class QVideoSink;

namespace occlusion {

class FaceView;

class LabWindow : public QMainWindow {
public:
    LabWindow(Lab* lab, QString dataset);
    ~LabWindow() override;

private:
    void loadDataset();
    void showSample(int row);
    void openImage();
    void toggleCamera();
    void cameraFrame(const QVideoFrame& frame);
    void setReferenceFromCurrent();
    void runBenchmark();
    void process(const QImage& image, const std::array<bool, kRegionCount>* truth, bool live = false);
    void refresh();

    Lab* lab_;
    QString dataset_dir_;
    std::vector<Sample> samples_;
    std::map<QString, WorkFrame> references_;  // per dataset person

    std::optional<WorkFrame> frame_;
    std::vector<Scores> scores_;
    std::vector<QImage> overlays_;
    std::optional<std::array<bool, kRegionCount>> truth_;

    QListWidget* list_ = nullptr;
    FaceView* view_ = nullptr;
    QComboBox* method_ = nullptr;
    QComboBox* overlay_ = nullptr;
    std::vector<QDoubleSpinBox*> thresholds_;
    QTableWidget* table_ = nullptr;
    QLabel* status_ = nullptr;
    QComboBox* camera_choice_ = nullptr;

    std::unique_ptr<QCamera> camera_;
    std::unique_ptr<QMediaCaptureSession> session_;
    std::unique_ptr<QVideoSink> sink_;
    bool busy_ = false;
    std::unique_ptr<OcclusionGate> gate_;  // camera mode
    QElapsedTimer live_clock_;
};

} // namespace occlusion
