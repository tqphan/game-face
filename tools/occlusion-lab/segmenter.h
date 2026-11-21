#pragma once

// MediaPipe's ImageSegmenter task through libmediapipe's C API, for the
// selfie multiclass model (selfie_multiclass_256x256.tflite). Declarations are
// transcribed from mediapipe/tasks/c/vision/image_segmenter/*.h and
// vision/core/image.h at MediaPipe v1.0.0 (6d31f1eb), the commit the pinned
// libmediapipe release is built from.

#include <QImage>
#include <QLibrary>
#include <QString>

#include <memory>
#include <vector>

namespace occlusion {

// The selfie multiclass model's classes, in output order.
enum SegmentClass { SegBackground, SegHair, SegBodySkin, SegFaceSkin, SegClothes, SegOthers, kSegClassCount };

class Segmenter {
public:
    static std::unique_ptr<Segmenter> create(const QString& library_path, const QString& model_path,
                                             QString* error);
    ~Segmenter();

    // One Grayscale8 confidence image (0..255) per class, the input's size.
    // image must be RGB888.
    bool segment(const QImage& image, std::vector<QImage>* masks, QString* error);

private:
    Segmenter() = default;
    struct Api;
    std::unique_ptr<Api> api_;
    void* segmenter_ = nullptr;
    QLibrary library_;
};

} // namespace occlusion
