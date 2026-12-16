# Downloads libmediapipe (the Tasks C API library) for the target platform from
# a GitHub Release of github.com/tqphan/libmediapipe, checks the zip's SHA-256,
# and extracts it. That repo builds it from MediaPipe's open-source tree,
# without the usage logger in PyPI's mediapipe wheels.
#
# Sets:
#   MEDIAPIPE_LIBRARY        full path to libmediapipe.{dll,so,dylib}
#   MEDIAPIPE_RUNTIME_FILES  the libraries that ship next to the app: libmediapipe,
#                            plus opencv_world<ver>.dll on Windows x86_64 (Linux,
#                            macOS and Windows arm64 link OpenCV statically)
#   MEDIAPIPE_LICENSE_FILES  MediaPipe's and OpenCV's licenses (both Apache-2.0)
#
# Offline builds: set GAME_FACE_MEDIAPIPE_ZIP to a local copy of the zip (its
# hash is still checked).
#
# Updating MediaPipe (or rebuilding the same version):
#   1. In tqphan/libmediapipe's .github/workflows/build.yml, set MEDIAPIPE_REF
#      (the default of env.MEDIAPIPE_REF) to the MediaPipe tag, and set
#      MEDIAPIPE_VERSION below to the same tag; the zip names contain it.
#   2. Push that change to libmediapipe with "[mediapipe release]" in the commit
#      message (or run its Build workflow with "release" checked). It builds
#      every platform and, if all pass their checks, publishes a Release tagged
#      mediapipe-<tag>-<short commit>.
#   3. Set MEDIAPIPE_RELEASE below to that release's tag and each _mp_sha256 to
#      the matching line of its SHA256SUMS.
#   4. If the version changed, re-check third_party/mediapipe_c/mediapipe_c_api.h
#      against that tag's mediapipe/tasks/c headers (struct layouts and function
#      signatures), then test tracking with the new library.

set(MEDIAPIPE_VERSION v1.4.0)
set(MEDIAPIPE_RELEASE mediapipe-v1.4.0-6efb870)
set(_mp_base https://github.com/tqphan/libmediapipe/releases/download/${MEDIAPIPE_RELEASE})

if(WIN32)
    # CMAKE_GENERATOR_PLATFORM (Visual Studio's -A) names the target when set;
    # CMAKE_SYSTEM_PROCESSOR is the host's.
    if(CMAKE_GENERATOR_PLATFORM)
        set(_mp_arch ${CMAKE_GENERATOR_PLATFORM})
    else()
        set(_mp_arch ${CMAKE_SYSTEM_PROCESSOR})
    endif()
    if(_mp_arch MATCHES "^(AMD64|x86_64|x64|X64)$")
        set(_mp_platform windows-x86_64)
        set(_mp_sha256 7590698957c4652d147a3c38caee98c81f53bb0ff4d34fc63247421d52db2115)
    elseif(_mp_arch MATCHES "^(ARM64|arm64|aarch64)$")
        # OpenCV is linked in, so the zip has no opencv_world DLL.
        set(_mp_platform windows-arm64)
        set(_mp_sha256 d5d150695969e6699018d03aad2eb33e94b4d5ef6f3bc80493e5c129c52b0b1a)
    else()
        message(FATAL_ERROR "libmediapipe is built for x86_64 and arm64 Windows only, not ${_mp_arch}.")
    endif()
    set(_mp_lib libmediapipe.dll)
elseif(APPLE)
    if(CMAKE_OSX_ARCHITECTURES AND NOT CMAKE_OSX_ARCHITECTURES STREQUAL "arm64")
        message(FATAL_ERROR "libmediapipe is built for arm64 macOS only; set CMAKE_OSX_ARCHITECTURES=arm64.")
    endif()
    if(NOT CMAKE_OSX_ARCHITECTURES AND NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
        message(FATAL_ERROR "libmediapipe is built for arm64 macOS only (Apple silicon), not ${CMAKE_SYSTEM_PROCESSOR}.")
    endif()
    set(_mp_platform macos-arm64)
    set(_mp_sha256 234e207cda65c00b31991f1bb9743510c3938f2df773933618491ced9cb01197)
    set(_mp_lib libmediapipe.dylib)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$")
    # Built on Ubuntu 24.04, so it needs glibc 2.39 or newer.
    set(_mp_platform linux-x86_64)
    set(_mp_sha256 e75571b2314471c96ed13278e05374a49f102822b08e0535955cdcc86399b59a)
    set(_mp_lib libmediapipe.so)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
    # Built on Ubuntu 24.04, so it needs glibc 2.39 or newer.
    set(_mp_platform linux-arm64)
    set(_mp_sha256 e9cadc3c1a376a55a96468bf16377783b19dab4c7cab6f1694f951a7b97efa6a)
    set(_mp_lib libmediapipe.so)
else()
    message(FATAL_ERROR "libmediapipe is built for Windows (x86_64, arm64), Linux (x86_64, arm64) "
                        "and macOS arm64 only, not ${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR}.")
endif()

set(_mp_zip_name libmediapipe-${MEDIAPIPE_VERSION}-${_mp_platform}.zip)
# MEDIAPIPE_RELEASE starts with "mediapipe-", which ci.yml's cache path matches.
set(_mp_dir ${CMAKE_BINARY_DIR}/_deps/${MEDIAPIPE_RELEASE}-${_mp_platform})
set(MEDIAPIPE_LIBRARY ${_mp_dir}/${_mp_lib})

if(NOT EXISTS ${MEDIAPIPE_LIBRARY})
    if(GAME_FACE_MEDIAPIPE_ZIP)
        set(_mp_zip ${GAME_FACE_MEDIAPIPE_ZIP})
        file(SHA256 ${_mp_zip} _mp_actual)
        if(NOT _mp_actual STREQUAL _mp_sha256)
            message(FATAL_ERROR "${_mp_zip}: SHA-256 ${_mp_actual} does not match ${_mp_sha256}")
        endif()
    else()
        set(_mp_zip ${CMAKE_BINARY_DIR}/_deps/${_mp_zip_name})
        message(STATUS "Downloading ${_mp_zip_name} (${MEDIAPIPE_RELEASE})")
        file(DOWNLOAD ${_mp_base}/${_mp_zip_name} ${_mp_zip}
            EXPECTED_HASH SHA256=${_mp_sha256}
            TLS_VERIFY ON
            STATUS _mp_status)
        list(GET _mp_status 0 _mp_code)
        if(NOT _mp_code EQUAL 0)
            message(FATAL_ERROR "Downloading ${_mp_zip_name} failed: ${_mp_status}")
        endif()
    endif()

    file(ARCHIVE_EXTRACT INPUT ${_mp_zip} DESTINATION ${_mp_dir})
    if(NOT EXISTS ${MEDIAPIPE_LIBRARY})
        message(FATAL_ERROR "${_mp_lib} not found in ${_mp_zip_name}")
    endif()
    if(NOT GAME_FACE_MEDIAPIPE_ZIP)
        file(REMOVE ${_mp_zip})
    endif()
endif()

file(GLOB MEDIAPIPE_RUNTIME_FILES ${_mp_dir}/*.dll ${_mp_dir}/*.so ${_mp_dir}/*.dylib)
set(MEDIAPIPE_LICENSE_FILES ${_mp_dir}/LICENSE.mediapipe ${_mp_dir}/LICENSE.opencv)

message(STATUS "MediaPipe ${MEDIAPIPE_VERSION} (${MEDIAPIPE_RELEASE}): ${MEDIAPIPE_LIBRARY}")

# MediaPipe's selfie multiclass segmenter (Apache 2.0, ~16 MB), which detects
# covered face parts (app/ui/occlusion_detector.h). Too big to commit; fetched
# once from MediaPipe's model storage, version 1, and checked. Under
# _deps/mediapipe-* so CI caches it with libmediapipe.
set(GAME_FACE_SEGMENTER_MODEL ${CMAKE_BINARY_DIR}/_deps/mediapipe-models/selfie_multiclass_256x256.tflite)
if(NOT EXISTS ${GAME_FACE_SEGMENTER_MODEL})
    message(STATUS "Downloading selfie_multiclass_256x256.tflite")
    file(DOWNLOAD
        https://storage.googleapis.com/mediapipe-models/image_segmenter/selfie_multiclass_256x256/float32/1/selfie_multiclass_256x256.tflite
        ${GAME_FACE_SEGMENTER_MODEL}.part
        EXPECTED_HASH SHA256=c6748b1253a99067ef71f7e26ca71096cd449baefa8f101900ea23016507e0e0
        TLS_VERIFY ON
        STATUS _seg_status)
    list(GET _seg_status 0 _seg_code)
    if(NOT _seg_code EQUAL 0)
        file(REMOVE ${GAME_FACE_SEGMENTER_MODEL}.part)
        message(FATAL_ERROR "Downloading selfie_multiclass_256x256.tflite failed: ${_seg_status}")
    endif()
    file(RENAME ${GAME_FACE_SEGMENTER_MODEL}.part ${GAME_FACE_SEGMENTER_MODEL})
endif()
set(GAME_FACE_MODELS ${GAME_FACE_FACE_MODEL} ${GAME_FACE_SEGMENTER_MODEL})

# Copies libmediapipe, the libraries it needs, and the models (face landmarker,
# segmenter) next to a target's binary, or into Contents/Frameworks and
# Contents/Resources of a macOS app bundle.
function(game_face_deploy_mediapipe target)
    get_target_property(bundle ${target} MACOSX_BUNDLE)
    if(APPLE AND bundle)
        set(lib_dir $<TARGET_BUNDLE_CONTENT_DIR:${target}>/Frameworks)
        set(model_dir $<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources)
    else()
        set(lib_dir $<TARGET_FILE_DIR:${target}>)
        set(model_dir $<TARGET_FILE_DIR:${target}>)
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory ${lib_dir} ${model_dir}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${MEDIAPIPE_RUNTIME_FILES} ${lib_dir}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${GAME_FACE_MODELS} ${model_dir}
        VERBATIM)
endfunction()

# Installs what game_face_deploy_mediapipe copies, plus the licenses. For a
# bundle, call after install(TARGETS ... BUNDLE).
function(game_face_install_mediapipe target)
    get_target_property(bundle ${target} MACOSX_BUNDLE)
    if(APPLE AND bundle)
        set(contents ${target}.app/Contents)
        install(FILES ${MEDIAPIPE_RUNTIME_FILES} DESTINATION ${contents}/Frameworks)
        install(FILES ${GAME_FACE_MODELS} DESTINATION ${contents}/Resources)
        install(FILES ${MEDIAPIPE_LICENSE_FILES} DESTINATION ${contents}/Resources/licenses)
    else()
        install(FILES ${MEDIAPIPE_RUNTIME_FILES} ${GAME_FACE_MODELS}
            DESTINATION ${CMAKE_INSTALL_BINDIR})
        install(FILES ${MEDIAPIPE_LICENSE_FILES}
            DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/game-face)
    endif()
endfunction()
