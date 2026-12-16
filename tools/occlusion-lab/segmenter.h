#pragma once

// MediaPipe's ImageSegmenter task through libmediapipe's C API, for the
// selfie multiclass model (selfie_multiclass_256x256.tflite). The declarations
// are game-face's, in third_party/mediapipe_c/mediapipe_c_api.h, which follow
// the pinned MediaPipe version.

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
