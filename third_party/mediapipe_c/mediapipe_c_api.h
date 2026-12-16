/*
 * Declarations for the MediaPipe Tasks C API exported by libmediapipe,
 * limited to what game-face uses (face landmarker, image segmenter, images).
 *
 * Originally transcribed from the ctypes bindings in PyPI's mediapipe 1.0.1
 * wheel (the .py files under mediapipe/tasks/python/{core,vision,components/containers}),
 * and checked against the C headers of MediaPipe v1.4.0 (mediapipe/tasks/c), the
 * source the library is now built from (see cmake/FetchMediaPipe.cmake). Re-check
 * them against those headers whenever MEDIAPIPE_VERSION changes: struct layouts
 * must match exactly (v1.4.0 grew MpBaseOptions, which every task's options
 * struct starts with, and renumbered MpDelegate).
 *
 * Functions are declared as pointer types because the library is loaded at
 * runtime. Status-returning functions return 0 (kMpOk) on success; on failure,
 * *error_msg receives a string that must be released with MpErrorFree.
 * Options structs are zero-initialised by the callers; zero is MediaPipe's
 * default for every field not set explicitly.
 */
#ifndef GAME_FACE_MEDIAPIPE_C_API_H
#define GAME_FACE_MEDIAPIPE_C_API_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { kMpOk = 0 };

/* core/base_options.h (MpDelegate, MpHostSystem). The default delegate is the
 * CPU (with XNNPACK); kMpDelegateDefault means the same. */
enum { kMpDelegateDefault = 0, kMpDelegateCpu = 1, kMpDelegateGpu = 2 };
enum { kMpHostSystemUnknown = 0, kMpHostSystemLinux = 1, kMpHostSystemMac = 2, kMpHostSystemWindows = 3 };

typedef struct MpBaseOptions {
    const char* model_asset_buffer;
    unsigned int model_asset_buffer_count;
    const char* model_asset_path;
    int file_descriptor;          /* -1 when unused */
    int delegate;                 /* enum MpDelegate */
    int host_environment;         /* enum MpHostEnvironment */
    int host_system;              /* enum MpHostSystem */
    const char* host_version;
    const char* ca_bundle_path;
    const char* app_id;
    const char* app_version;
    /* New in v1.4.0. Zero for all of them keeps the delegate's defaults: the
     * CPU delegate's options are only applied when cpu_num_threads > 0 or
     * cpu_use_xnnpack is set, the GPU and NPU ones only for those delegates. */
    const char* npu_dispatch_library_dir;
    int cpu_num_threads;          /* <= 0: MediaPipe's default */
    bool cpu_use_xnnpack;
    const char* gpu_cached_kernel_path;
    const char* gpu_serialized_model_dir;
    const char* gpu_model_token;
    int gpu_backend;              /* enum MpGpuBackend */
    uintptr_t litert_runtime_handle;
    uintptr_t litert_gpu_accelerator_handle;
    const void* litert_runtime_context;
} MpBaseOptions;

/* vision/core/vision_task_running_mode.py */
enum { kMpRunningModeImage = 1, kMpRunningModeVideo = 2, kMpRunningModeLiveStream = 3 };

/* vision/core/image.py */
enum { kMpImageFormatSrgb = 1, kMpImageFormatSrgba = 2, kMpImageFormatGray8 = 3 };

/* components/containers/landmark_c.py */
typedef struct MpNormalizedLandmark {
    float x;
    float y;
    float z;
    bool has_visibility;
    float visibility;
    bool has_presence;
    float presence;
    const char* name;
} MpNormalizedLandmark;

typedef struct MpNormalizedLandmarks {
    MpNormalizedLandmark* landmarks;
    uint32_t landmarks_count;
} MpNormalizedLandmarks;

/* components/containers/category_c.py */
typedef struct MpCategory {
    int index;
    float score;
    const char* category_name;
    const char* display_name;
} MpCategory;

typedef struct MpCategories {
    MpCategory* categories;
    uint32_t categories_count;
} MpCategories;

/* components/containers/matrix_c.py. data is column-major: element (row r,
 * column c) is data[c * rows + r] (checked against MediaPipe v1.4.0's
 * mediapipe/tasks/c/components/containers/matrix.h and matrix_converter.cc,
 * which memcpy an Eigen::MatrixXf). */
typedef struct MpMatrix {
    uint32_t rows;
    uint32_t cols;
    float* data;
} MpMatrix;

typedef void* MpImagePtr;

/* vision/face_landmarker/face_landmarker.h and face_landmarker_result.h */
typedef struct MpFaceLandmarkerResult {
    MpNormalizedLandmarks* face_landmarks;
    uint32_t face_landmarks_count;
    MpCategories* face_blendshapes;
    uint32_t face_blendshapes_count;
    MpMatrix* facial_transformation_matrixes;
    uint32_t facial_transformation_matrixes_count;
} MpFaceLandmarkerResult;

/* Live-stream mode only; game-face uses image and video modes. */
typedef void (*MpFaceLandmarkerResultCallback)(void* user_data, int status, const char* error_msg,
                                               const MpFaceLandmarkerResult* result, MpImagePtr image,
                                               int64_t timestamp_ms);

typedef struct MpFaceLandmarkerOptions {
    MpBaseOptions base_options;
    int running_mode;
    int num_faces;
    float min_face_detection_confidence;
    float min_face_presence_confidence;
    float min_tracking_confidence;
    bool output_face_blendshapes;
    bool output_facial_transformation_matrixes;
    MpFaceLandmarkerResultCallback result_callback;  /* live-stream mode only */
    void* result_callback_user_data;                 /* passed to result_callback */
} MpFaceLandmarkerOptions;

typedef void* MpFaceLandmarkerPtr;

typedef int (*MpFaceLandmarkerCreateFn)(const MpFaceLandmarkerOptions* options,
                                        MpFaceLandmarkerPtr* landmarker, char** error_msg);
/* image_processing_options may be NULL. */
typedef int (*MpFaceLandmarkerDetectImageFn)(MpFaceLandmarkerPtr landmarker, MpImagePtr image,
                                             const void* image_processing_options,
                                             MpFaceLandmarkerResult* result, char** error_msg);
typedef int (*MpFaceLandmarkerDetectForVideoFn)(MpFaceLandmarkerPtr landmarker, MpImagePtr image,
                                                const void* image_processing_options,
                                                int64_t timestamp_ms,
                                                MpFaceLandmarkerResult* result, char** error_msg);
typedef void (*MpFaceLandmarkerCloseResultFn)(MpFaceLandmarkerResult* result);
typedef int (*MpFaceLandmarkerCloseFn)(MpFaceLandmarkerPtr landmarker, char** error_msg);

/* Copies the pixels; rows must be tightly packed (width * channels bytes).
 * data_size is the number of bytes in data. */
typedef int (*MpImageCreateFromUint8DataFn)(int format, int width, int height,
                                            const uint8_t* data, int data_size,
                                            MpImagePtr* image, char** error_msg);
typedef void (*MpImageFreeFn)(MpImagePtr image);

typedef void (*MpErrorFreeFn)(char* error_msg);

/* vision/core/image.h: reading an image the library made (masks). Float data
 * is contiguous, width * height values. */
enum { kMpImageFormatVec32F1 = 9 };
typedef int (*MpImageGetWidthFn)(MpImagePtr image);
typedef int (*MpImageGetHeightFn)(MpImagePtr image);
typedef int (*MpImageDataFloat32Fn)(MpImagePtr image, const float** out, char** error_msg);

/* vision/image_segmenter/image_segmenter.h and image_segmenter_result.h.
 * display_names_locale must not be NULL: the library makes a std::string of it. */
struct MpImageSegmenterResult;
/* Live-stream mode only. */
typedef void (*MpImageSegmenterResultCallback)(void* user_data, int status, const char* error_msg,
                                               const struct MpImageSegmenterResult* result, MpImagePtr image,
                                               int64_t timestamp_ms);

typedef struct MpImageSegmenterOptions {
    MpBaseOptions base_options;
    int running_mode;
    const char* display_names_locale;
    bool output_confidence_masks;
    bool output_category_mask;
    MpImageSegmenterResultCallback result_callback;  /* live-stream mode only */
    void* result_callback_user_data;                 /* passed to result_callback */
} MpImageSegmenterOptions;

typedef struct MpImageSegmenterResult {
    MpImagePtr* confidence_masks;  /* one per class, Vec32F1, the input's size */
    uint32_t confidence_masks_count;
    MpImagePtr category_mask;
    uint32_t has_category_mask;
    float* quality_scores;
    uint32_t quality_scores_count;
} MpImageSegmenterResult;

typedef void* MpImageSegmenterPtr;

typedef int (*MpImageSegmenterCreateFn)(MpImageSegmenterOptions* options, MpImageSegmenterPtr* segmenter,
                                        char** error_msg);
/* image_processing_options may be NULL. */
typedef int (*MpImageSegmenterSegmentImageFn)(MpImageSegmenterPtr segmenter, MpImagePtr image,
                                              const void* image_processing_options,
                                              MpImageSegmenterResult* result, char** error_msg);
typedef void (*MpImageSegmenterCloseResultFn)(MpImageSegmenterResult* result);
typedef int (*MpImageSegmenterCloseFn)(MpImageSegmenterPtr segmenter, char** error_msg);

#ifdef __cplusplus
}
#endif

#endif /* GAME_FACE_MEDIAPIPE_C_API_H */
