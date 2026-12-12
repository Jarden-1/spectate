cmake_minimum_required(VERSION 3.22)
project(spectate_mobile_tests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.10 REQUIRED COMPONENTS Core Network)
enable_testing()

set(repo "${CMAKE_CURRENT_LIST_DIR}/../../..")
set(RATCAST_GENERATED_INCLUDE "" CACHE PATH "Directory containing generated ratcast/export.h")
add_executable(encoder_release encoder_release.cpp ../src/mobile_encoder.cpp
    "${repo}/libratcast/src/core/buffer.cpp")
target_include_directories(encoder_release PRIVATE ../src "${repo}/engine/include"
    "${repo}/libratcast/include" "${RATCAST_GENERATED_INCLUDE}")
target_compile_definitions(encoder_release PRIVATE RATCAST_STATIC_DEFINE)
target_link_libraries(encoder_release PRIVATE Qt6::Core)
add_test(NAME encoder_release COMMAND encoder_release)

add_executable(room_recovery room_recovery.cpp ../src/room_session.cpp)
target_include_directories(room_recovery PRIVATE ../src)
target_link_libraries(room_recovery PRIVATE Qt6::Core Qt6::Network)
if(MSVC)
    target_compile_options(room_recovery PRIVATE /utf-8)
endif()
find_program(NODE node REQUIRED)
add_test(NAME room_recovery COMMAND "${NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/room-recovery.mjs"
         $<TARGET_FILE:room_recovery>)
set_tests_properties(room_recovery encoder_release PROPERTIES TIMEOUT 25)
