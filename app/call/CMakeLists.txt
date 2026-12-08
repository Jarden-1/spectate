# Ratcast.Call: CallController, a room as QML sees it — make one or join one,
# talk, share and watch — over client's Call, and the members it lists;
# PeopleController, the people one knows (client's People); QrCode, a link
# drawn for a phone's camera. A
# static QML module: the app links its plugin.

qt_add_library(ratcast_call STATIC
    chat/attachments.cpp
    chat/attachments.h
    chat/call_chat.cpp
    call_controller.cpp
    call_controller.h
    media/call_devices.cpp
    media/call_hearing.cpp
    media/call_statistics.cpp
    media/call_recording.cpp
    media/call_sharing.cpp
    media/spectate_stream_quality.cpp
    media/spectate_stream_quality.h
    spectate_call.cpp
    chat/chat_model.cpp
    chat/chat_model.h
    members_model.cpp
    members_model.h
    people_controller.cpp
    people_controller.h
    qr_code.cpp
    qr_code.h
)
qt_add_qml_module(ratcast_call
    URI     Ratcast.Call
    VERSION 1.0
    OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/qml/Ratcast/Call"
    DEPENDENCIES Ratcast.Video
)

target_include_directories(ratcast_call
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/chat"
)
target_link_libraries(ratcast_call PUBLIC Qt6::Quick ratcast::client ratcast_video PRIVATE qrcodegen)
target_compile_definitions(ratcast_call PRIVATE
    RATCAST_DEFAULT_SERVER="${RATCAST_DEFAULT_SERVER}")
ratcast_target_defaults(ratcast_call)

if(RATCAST_BUILD_TESTS)
    add_subdirectory(tests)
endif()
