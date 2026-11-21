#include "game_face/core/image_segmenter.h"

#include "dynamic_library.h"

#include <mediapipe_c_api.h>

#include <cstring>

namespace game_face {

struct ImageSegmenter::Impl {
    detail::DynamicLibrary library;

    MpImageSegmenterCreateFn create = nullptr;
    MpImageSegmenterSegmentImageFn segmentImage = nullptr;
    MpImageSegmenterCloseResultFn closeResult = nullptr;
    MpImageSegmenterCloseFn close = nullptr;
    MpImageCreateFromUint8DataFn createImage = nullptr;
    MpImageFreeFn freeImage = nullptr;
    MpImageGetWidthFn imageWidth = nullptr;
    MpImageGetHeightFn imageHeight = nullptr;
    MpImageDataFloat32Fn imageData = nullptr;
    MpErrorFreeFn freeError = nullptr;

    MpImageSegmenterPtr segmenter = nullptr;
    std::vector<std::uint8_t> packed;  // reused buffer for strided images

    ~Impl()
    {
        if (segmenter && close) {
            char* error = nullptr;
            close(segmenter, &error);
            freeErrorMessage(error);
        }
    }

    std::string takeError(char* error, const char* context) const
    {
        std::string message = context;
        if (error) {
            message += ": ";
            message += error;
            freeErrorMessage(error);
        }
        return message;
    }

    void freeErrorMessage(char* error) const
    {
        if (error && freeError)
            freeError(error);
    }
};

ImageSegmenter::ImageSegmenter(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl))
{
}

ImageSegmenter::~ImageSegmenter() = default;

Result<std::unique_ptr<ImageSegmenter>> ImageSegmenter::create(const std::filesystem::path& library_path,
                                                               const std::filesystem::path& model_path)
{
    auto impl = std::make_unique<Impl>();
    if (auto error = impl->library.open(library_path); !error.empty())
        return failure("could not load " + library_path.string() + ": " + error);
    const bool ok = impl->library.resolve(impl->create, "MpImageSegmenterCreate")
        && impl->library.resolve(impl->segmentImage, "MpImageSegmenterSegmentImage")
        && impl->library.resolve(impl->closeResult, "MpImageSegmenterCloseResult")
        && impl->library.resolve(impl->close, "MpImageSegmenterClose")
        && impl->library.resolve(impl->createImage, "MpImageCreateFromUint8Data")
        && impl->library.resolve(impl->freeImage, "MpImageFree")
        && impl->library.resolve(impl->imageWidth, "MpImageGetWidth")
        && impl->library.resolve(impl->imageHeight, "MpImageGetHeight")
        && impl->library.resolve(impl->imageData, "MpImageDataFloat32")
        && impl->library.resolve(impl->freeError, "MpErrorFree");
    if (!ok)
        return failure(library_path.string() + " is missing MediaPipe image segmenter functions (version mismatch?)");
    if (!std::filesystem::exists(model_path))
        return failure("model not found: " + model_path.string());

    const std::string model = model_path.string();
    MpImageSegmenterOptions options{};
    options.base_options.model_asset_path = model.c_str();
    options.base_options.file_descriptor = -1;
    options.base_options.delegate = kMpDelegateCpu;
#if defined(_WIN32)
    options.base_options.host_system = kMpHostSystemWindows;
#elif defined(__APPLE__)
    options.base_options.host_system = kMpHostSystemMac;
#elif defined(__linux__)
    options.base_options.host_system = kMpHostSystemLinux;
#endif
    options.running_mode = kMpRunningModeImage;
    options.display_names_locale = "en";
    options.output_confidence_masks = true;
    options.output_category_mask = false;

    char* error = nullptr;
    if (impl->create(&options, &impl->segmenter, &error) != kMpOk || !impl->segmenter)
        return failure(impl->takeError(error, "could not create image segmenter"));
    return std::unique_ptr<ImageSegmenter>(new ImageSegmenter(std::move(impl)));
}

Result<ImageSegmenter::Masks> ImageSegmenter::segment(const RgbImageView& image)
{
    Impl& d = *impl_;
    if (!image.data || image.width <= 0 || image.height <= 0 || image.stride < image.width * 3)
        return failure("invalid image");

    const int row_bytes = image.width * 3;
    const std::uint8_t* pixels = image.data;
    if (image.stride != row_bytes) {
        d.packed.resize(static_cast<std::size_t>(row_bytes) * image.height);
        for (int y = 0; y < image.height; ++y)
            std::memcpy(d.packed.data() + static_cast<std::size_t>(y) * row_bytes,
                        image.data + static_cast<std::size_t>(y) * image.stride, row_bytes);
        pixels = d.packed.data();
    }

    MpImagePtr mp_image = nullptr;
    char* error = nullptr;
    if (d.createImage(kMpImageFormatSrgb, image.width, image.height, pixels, row_bytes * image.height, &mp_image,
                      &error) != kMpOk) {
        return failure(d.takeError(error, "could not create image"));
    }
    MpImageSegmenterResult result{};
    const int status = d.segmentImage(d.segmenter, mp_image, nullptr, &result, &error);
    d.freeImage(mp_image);
    if (status != kMpOk)
        return failure(d.takeError(error, "segmentation failed"));

    Masks masks;
    std::string problem;
    for (std::uint32_t i = 0; i < result.confidence_masks_count && problem.empty(); ++i) {
        MpImagePtr m = result.confidence_masks[i];
        const int w = d.imageWidth(m);
        const int h = d.imageHeight(m);
        const float* data = nullptr;
        if (d.imageData(m, &data, &error) != kMpOk || !data) {
            problem = d.takeError(error, "could not read a confidence mask");
            break;
        }
        if (i == 0) {
            masks.width = w;
            masks.height = h;
        } else if (w != masks.width || h != masks.height) {
            problem = "confidence masks differ in size";
            break;
        }
        masks.classes.emplace_back(data, data + static_cast<std::size_t>(w) * h);
    }
    d.closeResult(&result);
    if (!problem.empty())
        return failure(problem);
    if (masks.classes.size() != kClassCount)
        return failure("expected " + std::to_string(kClassCount) + " confidence masks, got "
                       + std::to_string(masks.classes.size()));
    return masks;
}

} // namespace game_face
