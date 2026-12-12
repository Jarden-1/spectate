cmake_minimum_required(VERSION 3.22)
project(spectate_android VERSION 0.1.20 LANGUAGES C CXX)

if(NOT ANDROID OR NOT ANDROID_ABI STREQUAL "arm64-v8a")
    message(FATAL_ERROR "Configure this source directory with Qt for Android, ABI arm64-v8a.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(RATCAST_ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")
list(APPEND CMAKE_MODULE_PATH "${RATCAST_ROOT}/cmake")
include(RatcastCompiler)

# Configure the transport and engines in their own binary directory.
set(RATCAST_BUILD_APP OFF)
set(RATCAST_BUILD_TESTS OFF)
set(RATCAST_BUILD_TOOLS OFF)
set(RATCAST_BUILD_BENCH OFF)
set(RATCAST_WITH_FFMPEG OFF CACHE STRING "Enable software video fallback in the Android app")
set(RATCAST_WITH_OPUS OFF CACHE STRING "Enable Android room audio")
add_subdirectory("${RATCAST_ROOT}" ratcast EXCLUDE_FROM_ALL)

# Use the isolated Spectate capture implementation only for this APK.
get_target_property(engine_sources ratcast_engine SOURCES)
list(FILTER engine_sources EXCLUDE REGEX "(^|/)android/screen_capture[.]cpp$")
set_property(TARGET ratcast_engine PROPERTY SOURCES "${engine_sources}")
target_sources(ratcast_engine PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/mobile_screen_capture.cpp")

# The Android engine already decodes through MediaCodec. Provide the native
# encoder behind the same interface when the optional FFmpeg backend is off.
if(NOT TARGET PkgConfig::RATCAST_FFMPEG)
    get_target_property(engine_sources ratcast_engine SOURCES)
    list(FILTER engine_sources EXCLUDE REGEX "(^|/)ffmpeg_unavailable\\.cpp$")
    set_property(TARGET ratcast_engine PROPERTY SOURCES "${engine_sources}")
    target_sources(ratcast_engine PRIVATE
        "${RATCAST_ROOT}/engine/src/android/mediacodec_encoder.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/hardware_video_backend.cpp"
    )
endif()

set(SPECTATE_ANDROID_OPUS_PREFIX "" CACHE PATH "Install prefix of Android arm64 Opus")
set(SPECTATE_ANDROID_AUDIO OFF)
if(TARGET PkgConfig::RATCAST_LIBOPUS)
    set(SPECTATE_ANDROID_AUDIO ON)
elseif(SPECTATE_ANDROID_OPUS_PREFIX)
    find_package(Opus 1.3 REQUIRED CONFIG
        PATHS "${SPECTATE_ANDROID_OPUS_PREFIX}/lib/cmake/Opus"
        NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
    get_target_property(engine_sources ratcast_engine SOURCES)
    list(FILTER engine_sources EXCLUDE REGEX "(^|/)opus_unavailable\\.cpp$")
    set_property(TARGET ratcast_engine PROPERTY SOURCES "${engine_sources}")
    target_sources(ratcast_engine PRIVATE
        "${RATCAST_ROOT}/engine/src/opus/audio_decoder.cpp"
        "${RATCAST_ROOT}/engine/src/opus/audio_encoder.cpp")
    target_link_libraries(ratcast_engine PRIVATE Opus::opus)
    if(Opus_VERSION VERSION_GREATER_EQUAL 1.5)
        target_compile_definitions(ratcast_engine PRIVATE RATCAST_OPUS_HAS_LBRR)
    endif()
    set(SPECTATE_ANDROID_AUDIO ON)
endif()

set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 6.10 REQUIRED COMPONENTS Quick QuickControls2 ShaderTools GuiPrivate Network)
qt_standard_project_setup(REQUIRES 6.10)
add_compile_definitions(QT_NO_KEYWORDS)
add_subdirectory("${RATCAST_ROOT}/app/video" ratcast-video)
add_subdirectory("${RATCAST_ROOT}/app/call" ratcast-call)

# Keep the shared controller and desktop build untouched. Only the private
# Android target may reuse a node, and only for the same live host lease.
set(controller "${RATCAST_ROOT}/app/call/call_controller.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${controller}")
file(READ "${controller}" mobile_controller)
if(NOT mobile_controller MATCHES "config[.]data_dir[.]clear[(][)][;]")
    message(FATAL_ERROR "Review the Android room identity override against CallController::start")
endif()
string(REPLACE "config.data_dir.clear();"
    "config.data_dir = property(\"mobileHostDirectory\").toString().toStdString();"
    mobile_controller "${mobile_controller}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/mobile_controller.cpp"
    CONTENT "${mobile_controller}" @ONLY)
get_target_property(call_sources ratcast_call SOURCES)
list(FILTER call_sources EXCLUDE REGEX "(^|/)call_controller[.]cpp$")
set_property(TARGET ratcast_call PROPERTY SOURCES "${call_sources}")
target_sources(ratcast_call PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/mobile_controller.cpp")

set(SPECTATE_ANDROID_ROOM_API "https://api.zhanghaoyang.cn/spectate" CACHE STRING
    "Room service base URL used by this APK")
configure_file(src/build_config.h.in generated/build_config.h @ONLY)

qt_add_executable(spectate_mobile
    src/main.cpp
    src/mobile_encoder.cpp
    src/mobile_encoder.h
    src/mobile_audio_record.cpp
    src/mobile_audio_record.h
    src/mobile_card_capture.cpp
    src/mobile_card_capture.h
    src/mobile_card_recognizer.cpp
    src/mobile_card_recognizer.h
    src/mobile_capture_image.cpp
    src/mobile_capture_image.h
    src/room_session.cpp
    src/room_session.h
)
target_include_directories(spectate_mobile PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
qt_add_qml_module(spectate_mobile
    URI Spectate.Mobile
    VERSION 1.0
    QML_FILES Main.qml RoomLobby.qml MobileButton.qml WatchTools.qml SpectateMarks.qml
              SpectateRoomRequest.qml SpectateLaserTrace.qml SpectateCardNote.qml
              MobileCard.qml WatchIcon.qml DockedTool.qml
              RoomActionSheet.qml NicknameDialog.qml
    DEPENDENCIES Ratcast.Call Ratcast.Video
)
qt_add_resources(spectate_mobile spectate_logo PREFIX /spectate
    BASE "${RATCAST_ROOT}/app/resources"
    FILES "${RATCAST_ROOT}/app/resources/ratcast.png")
set(SPECTATE_ANDROID_CARD_INDEX "" CACHE FILEPATH "Locally generated card recognition index for preview builds")
if(SPECTATE_ANDROID_CARD_INDEX)
    if(NOT EXISTS "${SPECTATE_ANDROID_CARD_INDEX}")
        message(FATAL_ERROR "Build the local card index with tools/make-card-index.py before packaging.")
    endif()
    set_source_files_properties("${SPECTATE_ANDROID_CARD_INDEX}" PROPERTIES QT_RESOURCE_ALIAS card-index.json)
    qt_add_resources(spectate_mobile mobile_card_index PREFIX /spectate/card-index FILES "${SPECTATE_ANDROID_CARD_INDEX}")
endif()
qt_add_resources(spectate_mobile mobile_card_art PREFIX /spectate/card-art
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art"
    FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/ammo.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/burn.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/charge.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/clock-face.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/coins.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/cooldown.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/crit.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/damage.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/flying.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/freeze.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/haste.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/heal.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/health.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/multicast.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/poison.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/rage.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/regen.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/reload.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/shield.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/slow.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/card-art/xp.png"
)
target_link_libraries(spectate_mobile PRIVATE
    Qt6::Quick Qt6::QuickControls2 Qt6::Network ratcast_call ratcast_callplugin ratcast_videoplugin)
ratcast_target_defaults(spectate_mobile)

set(android_package "${CMAKE_CURRENT_BINARY_DIR}/android-package")
set(qt_android_gradle "${Qt6_DIR}/../../../src/android/templates/build.gradle")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${qt_android_gradle}")
file(READ "${qt_android_gradle}" SPECTATE_QT_GRADLE_TEMPLATE)
configure_file(android/build.gradle.in "${android_package}/build.gradle" @ONLY)
configure_file(android/AndroidManifest.xml "${android_package}/AndroidManifest.xml" COPYONLY)
foreach(name IN ITEMS CaptureTransition CaptureSize OverlayChat GameLauncher SpectateActivity StallDiagnostics ScreenEvents GameOverlay
                      OverlayDockPosition OverlayMenuLayout MicrophoneRecorder
                      AppUpdates UpdateRelease UpdateProvider UpdatePackage UpdateTransfer UpdateDownloadService)
    configure_file("android/src/spectate/mobile/${name}.java"
        "${android_package}/src/spectate/mobile/${name}.java" COPYONLY)
endforeach()
set(SPECTATE_ANDROID_UPDATE_KEY_FILE "" CACHE FILEPATH "Local preview channel access key")
set(UPDATE_KEY "")
if(SPECTATE_ANDROID_UPDATE_KEY_FILE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${SPECTATE_ANDROID_UPDATE_KEY_FILE}")
    file(READ "${SPECTATE_ANDROID_UPDATE_KEY_FILE}" UPDATE_KEY)
    string(STRIP "${UPDATE_KEY}" UPDATE_KEY)
    string(LENGTH "${UPDATE_KEY}" key_length)
    if(NOT key_length EQUAL 64 OR NOT UPDATE_KEY MATCHES "^[0-9a-f]+$")
        message(FATAL_ERROR "Invalid Android update key")
    endif()
endif()
configure_file(android/UpdateChannel.java.in "${android_package}/src/spectate/mobile/UpdateChannel.java" @ONLY)
configure_file(android/update_paths.xml "${android_package}/res/xml/update_paths.xml" COPYONLY)
configure_file(android/src/spectate/mobile/ProjectionService.java
    "${android_package}/src/ratcast/engine/ProjectionService.java" COPYONLY)
configure_file("${RATCAST_ROOT}/app/resources/ratcast.png"
    "${android_package}/res/drawable/spectate.png" COPYONLY)
get_target_property(java_dir ratcast_engine RATCAST_ANDROID_JAVA_DIR)
get_target_property(java_files ratcast_engine RATCAST_ANDROID_JAVA)
foreach(java_file IN LISTS java_files)
    get_filename_component(java_name "${java_file}" NAME)
    if(java_name STREQUAL "ScreenShare.java" OR java_name STREQUAL "ScreenConsent.java")
        configure_file("android/src/spectate/mobile/${java_name}"
            "${android_package}/src/${java_file}" COPYONLY)
    else()
        configure_file("${java_dir}/${java_file}" "${android_package}/src/${java_file}" COPYONLY)
    endif()
endforeach()

set(runtime_libs)
if(TARGET PkgConfig::RATCAST_FFMPEG)
    get_target_property(ffmpeg_libs PkgConfig::RATCAST_FFMPEG INTERFACE_LINK_LIBRARIES)
    list(FILTER ffmpeg_libs INCLUDE REGEX "\\.so$")
    list(APPEND runtime_libs ${ffmpeg_libs})
endif()
set(SPECTATE_ANDROID_OPENSSL_DIR "" CACHE PATH "Directory with arm64 libssl_3.so and libcrypto_3.so")
if(SPECTATE_ANDROID_ROOM_API MATCHES "^https://")
    foreach(ssl_lib libcrypto_3.so libssl_3.so)
        if(NOT EXISTS "${SPECTATE_ANDROID_OPENSSL_DIR}/${ssl_lib}")
            message(FATAL_ERROR "Set SPECTATE_ANDROID_OPENSSL_DIR to the Android arm64 Qt OpenSSL libraries.")
        endif()
        list(APPEND runtime_libs "${SPECTATE_ANDROID_OPENSSL_DIR}/${ssl_lib}")
    endforeach()
endif()

set_target_properties(spectate_mobile PROPERTIES
    QT_ANDROID_PACKAGE_SOURCE_DIR "${android_package}"
    QT_ANDROID_PACKAGE_NAME "cn.zhanghaoyang.spectate.mobile"
    QT_ANDROID_APP_NAME "Bazaar Spectate"
    QT_ANDROID_APP_ICON "@drawable/spectate"
    QT_ANDROID_MIN_SDK_VERSION 29
    QT_ANDROID_TARGET_SDK_VERSION 36
    QT_ANDROID_VERSION_NAME "${PROJECT_VERSION}"
    QT_ANDROID_VERSION_CODE 21
    QT_ANDROID_EXTRA_LIBS "${runtime_libs}"
)
