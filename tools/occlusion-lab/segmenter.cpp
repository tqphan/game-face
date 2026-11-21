#include "segmenter.h"

#include <mediapipe_c_api.h>

#include <algorithm>
#include <cstdint>

namespace occlusion {

namespace {

// image_segmenter.h: MpImageSegmenterOptions.
struct SegmenterOptions {
    MpBaseOptions base_options;
    int running_mode;
    const char* display_names_locale;
    bool output_confidence_masks;
    bool output_category_mask;
    void (*result_callback)(int status, const void* result, void* image, int64_t timestamp_ms);
};

// image_segmenter_result.h: MpImageSegmenterResult.
struct SegmenterResult {
    MpImagePtr* confidence_masks;
    uint32_t confidence_masks_count;
    MpImagePtr category_mask;
    uint32_t has_category_mask;
    float* quality_scores;
    uint32_t quality_scores_count;
};

using CreateFn = int (*)(SegmenterOptions*, void**, char**);
using SegmentImageFn = int (*)(void*, MpImagePtr, const void*, SegmenterResult*, char**);
using CloseResultFn = void (*)(SegmenterResult*);
using CloseFn = int (*)(void*, char**);
using ImageWidthFn = int (*)(MpImagePtr);
using ImageDataFloat32Fn = int (*)(MpImagePtr, const float**, char**);

} // namespace

struct Segmenter::Api {
    CreateFn create = nullptr;
    SegmentImageFn segmentImage = nullptr;
    CloseResultFn closeResult = nullptr;
    CloseFn close = nullptr;
    MpImageCreateFromUint8DataFn createImage = nullptr;
    MpImageFreeFn freeImage = nullptr;
    ImageWidthFn width = nullptr;
    ImageWidthFn height = nullptr;
    ImageDataFloat32Fn dataFloat32 = nullptr;
    MpErrorFreeFn freeError = nullptr;

    QString take(char* error, const char* context) const
    {
        QString message = QString::fromUtf8(context);
        if (error) {
            message += QStringLiteral(": ") + QString::fromUtf8(error);
            if (freeError)
                freeError(error);
        }
        return message;
    }
};

std::unique_ptr<Segmenter> Segmenter::create(const QString& library_path, const QString& model_path,
                                             QString* error)
{
    std::unique_ptr<Segmenter> s(new Segmenter);
    s->api_ = std::make_unique<Api>();
    Api& a = *s->api_;
    s->library_.setFileName(library_path);
    if (!s->library_.load()) {
        *error = s->library_.errorString();
        return nullptr;
    }
    auto resolve = [&](auto& fn, const char* name) {
        fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(s->library_.resolve(name));
        return fn != nullptr;
    };
    const bool ok = resolve(a.create, "MpImageSegmenterCreate")
        && resolve(a.segmentImage, "MpImageSegmenterSegmentImage")
        && resolve(a.closeResult, "MpImageSegmenterCloseResult")
        && resolve(a.close, "MpImageSegmenterClose")
        && resolve(a.createImage, "MpImageCreateFromUint8Data")
        && resolve(a.freeImage, "MpImageFree")
        && resolve(a.width, "MpImageGetWidth")
        && resolve(a.height, "MpImageGetHeight")
        && resolve(a.dataFloat32, "MpImageDataFloat32")
        && resolve(a.freeError, "MpErrorFree");
    if (!ok) {
        *error = QStringLiteral("libmediapipe has no image segmenter C API");
        return nullptr;
    }

    const QByteArray model = model_path.toUtf8();
    SegmenterOptions options{};
    options.base_options.model_asset_path = model.constData();
    options.base_options.file_descriptor = -1;
    options.base_options.delegate = kMpDelegateCpu;
#if defined(Q_OS_WIN)
    options.base_options.host_system = kMpHostSystemWindows;
#elif defined(Q_OS_MACOS)
    options.base_options.host_system = kMpHostSystemMac;
#else
    options.base_options.host_system = kMpHostSystemLinux;
#endif
    options.running_mode = kMpRunningModeImage;
    options.display_names_locale = "en";  // the C API makes a std::string of it: never null
    options.output_confidence_masks = true;
    options.output_category_mask = false;

    char* err = nullptr;
    if (a.create(&options, &s->segmenter_, &err) != kMpOk || !s->segmenter_) {
        *error = a.take(err, "could not create image segmenter");
        return nullptr;
    }
    return s;
}

Segmenter::~Segmenter()
{
    if (segmenter_ && api_) {
        char* err = nullptr;
        api_->close(segmenter_, &err);
        if (err)
            api_->freeError(err);
    }
}

bool Segmenter::segment(const QImage& image, std::vector<QImage>* masks, QString* error)
{
    const Api& a = *api_;
    const QImage rgb = image.format() == QImage::Format_RGB888 ? image : image.convertToFormat(QImage::Format_RGB888);
    const int row = rgb.width() * 3;
    QByteArray packed(row * rgb.height(), Qt::Uninitialized);
    for (int y = 0; y < rgb.height(); ++y)
        std::copy_n(rgb.constScanLine(y), row, packed.data() + static_cast<qsizetype>(y) * row);

    MpImagePtr mp = nullptr;
    char* err = nullptr;
    if (a.createImage(kMpImageFormatSrgb, rgb.width(), rgb.height(),
                      reinterpret_cast<const uint8_t*>(packed.constData()), static_cast<int>(packed.size()),
                      &mp, &err) != kMpOk) {
        *error = a.take(err, "could not create image");
        return false;
    }
    SegmenterResult result{};
    const int status = a.segmentImage(segmenter_, mp, nullptr, &result, &err);
    a.freeImage(mp);
    if (status != kMpOk) {
        *error = a.take(err, "segmentation failed");
        return false;
    }

    masks->clear();
    bool ok = true;
    for (uint32_t i = 0; i < result.confidence_masks_count; ++i) {
        MpImagePtr m = result.confidence_masks[i];
        const int w = a.width(m);
        const int h = a.height(m);
        const float* data = nullptr;
        if (a.dataFloat32(m, &data, &err) != kMpOk || !data) {
            *error = a.take(err, "could not read confidence mask");
            ok = false;
            break;
        }
        QImage out(w, h, QImage::Format_Grayscale8);
        for (int y = 0; y < h; ++y) {
            uchar* line = out.scanLine(y);
            for (int x = 0; x < w; ++x)
                line[x] = static_cast<uchar>(std::clamp(data[y * w + x], 0.0f, 1.0f) * 255.0f + 0.5f);
        }
        masks->push_back(out.size() == rgb.size() ? out : out.scaled(rgb.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    }
    a.closeResult(&result);
    if (ok && masks->size() != kSegClassCount) {
        *error = QStringLiteral("expected %1 confidence masks, got %2").arg(kSegClassCount).arg(masks->size());
        ok = false;
    }
    return ok;
}

} // namespace occlusion
