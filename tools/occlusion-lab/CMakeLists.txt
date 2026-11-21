# occlusion-lab: an experimental tool comparing ways to detect covered face
# regions. Not installed or shipped.
find_package(Qt6 6.5 REQUIRED COMPONENTS Gui Widgets Multimedia)

# The segmenter model comes with the other MediaPipe files
# (cmake/FetchMediaPipe.cmake, game_face_deploy_mediapipe).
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
