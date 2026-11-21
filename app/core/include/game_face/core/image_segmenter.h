#pragma once

#include "face_tracker.h"
#include "result.h"

#include <filesystem>
#include <memory>
#include <vector>

namespace game_face {

// MediaPipe's image segmenter from libmediapipe, loaded at runtime, for the
// selfie multiclass model (selfie_multiclass_256x256.tflite). Not
// thread-safe: create and use each instance on one thread.
class ImageSegmenter {
public:
    // The selfie multiclass model's classes, in output order.
    enum Class { Background, Hair, BodySkin, FaceSkin, Clothes, Others, kClassCount };

    // One confidence mask (0..1) per class, the input's size, row-major.
    struct Masks {
        int width = 0;
        int height = 0;
        std::vector<std::vector<float>> classes;
    };

    static Result<std::unique_ptr<ImageSegmenter>> create(const std::filesystem::path& library_path,
                                                         const std::filesystem::path& model_path);
    ~ImageSegmenter();

    ImageSegmenter(const ImageSegmenter&) = delete;
    ImageSegmenter& operator=(const ImageSegmenter&) = delete;

    Result<Masks> segment(const RgbImageView& image);

private:
    struct Impl;
    explicit ImageSegmenter(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace game_face
