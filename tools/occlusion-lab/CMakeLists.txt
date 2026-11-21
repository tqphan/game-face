# occlusion-lab: an experimental tool comparing ways to detect covered face
# regions. Not installed or shipped.
find_package(Qt6 6.5 REQUIRED COMPONENTS Gui Widgets Multimedia)

# MediaPipe's selfie multiclass segmenter (Apache 2.0), fetched once into the
# build tree and checked against its SHA-256.
set(_seg_model ${CMAKE_BINARY_DIR}/_deps/occlusion-models/selfie_multiclass_256x256.tflite)
if(NOT EXISTS ${_seg_model})
    message(STATUS "Downloading selfie_multiclass_256x256.tflite")
    file(DOWNLOAD
        https://storage.googleapis.com/mediapipe-models/image_segmenter/selfie_multiclass_256x256/float32/latest/selfie_multiclass_256x256.tflite
        ${_seg_model}.part
        EXPECTED_HASH SHA256=c6748b1253a99067ef71f7e26ca71096cd449baefa8f101900ea23016507e0e0
        TLS_VERIFY ON STATUS _seg_status)
    list(GET _seg_status 0 _seg_code)
    if(_seg_code EQUAL 0)
        file(RENAME ${_seg_model}.part ${_seg_model})
    else()
        file(REMOVE ${_seg_model}.part)
        message(WARNING "Could not download the segmenter model (${_seg_status}); occlusion-lab won't start without it.")
    endif()
endif()

qt_add_executable(occlusion-lab
    main.cpp
    lab.cpp lab.h
    lab_window.cpp lab_window.h
    methods.cpp methods.h
    regions.cpp regions.h
    segmenter.cpp segmenter.h
    sweep.cpp sweep.h
    gate.cpp gate.h
    clips.cpp clips.h
)
# Optimised even in Debug builds, so the per-method timings mean something.
if(NOT MSVC)
    target_compile_options(occlusion-lab PRIVATE -O2)
endif()
target_include_directories(occlusion-lab PRIVATE ${PROJECT_SOURCE_DIR}/third_party/mediapipe_c)
target_link_libraries(occlusion-lab PRIVATE game_face_core Qt6::Gui Qt6::Widgets Qt6::Multimedia)
game_face_deploy_mediapipe(occlusion-lab)
if(EXISTS ${_seg_model})
    add_custom_command(TARGET occlusion-lab POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_seg_model} $<TARGET_FILE_DIR:occlusion-lab>
        VERBATIM)
endif()
