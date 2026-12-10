cmake_minimum_required(VERSION 3.24)
project(OpenIPCPhoneBridge VERSION 0.1.0 LANGUAGES CXX)

include(CTest)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick Network)

qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)

set(FFMPEG_ROOT "$ENV{FFMPEG_ROOT}" CACHE PATH "FFmpeg development root")
find_path(FFMPEG_INCLUDE_DIR libavcodec/avcodec.h
    HINTS "${FFMPEG_ROOT}/include")
find_library(AVCODEC_LIBRARY avcodec HINTS "${FFMPEG_ROOT}/lib")
find_library(AVUTIL_LIBRARY avutil HINTS "${FFMPEG_ROOT}/lib")
find_library(SWSCALE_LIBRARY swscale HINTS "${FFMPEG_ROOT}/lib")

if (NOT FFMPEG_INCLUDE_DIR OR NOT AVCODEC_LIBRARY OR NOT AVUTIL_LIBRARY OR NOT SWSCALE_LIBRARY)
    message(FATAL_ERROR "FFmpeg development files missing. Set FFMPEG_ROOT to an FFmpeg dev package.")
endif()

qt_add_executable(OpenIPCPhoneBridge
    src/main.cpp
    src/BridgeReceiver.cpp
    src/BridgeReceiver.hpp
    src/FrameProvider.cpp
    src/FrameProvider.hpp
)

qt_add_qml_module(OpenIPCPhoneBridge
    URI OpenIPCPhoneBridge
    VERSION 1.0
    QML_FILES qml/Main.qml
)

target_include_directories(OpenIPCPhoneBridge PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${FFMPEG_INCLUDE_DIR}"
)
target_link_libraries(OpenIPCPhoneBridge PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Network
    "${AVCODEC_LIBRARY}" "${AVUTIL_LIBRARY}" "${SWSCALE_LIBRARY}"
)

if (WIN32)
    target_compile_definitions(OpenIPCPhoneBridge PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

if (BUILD_TESTING)
    add_executable(OpenIPCPhoneBridgeTests
        tests/receiver_matrix_test.cpp
        src/BridgeReceiver.cpp
        src/BridgeReceiver.hpp
    )
    target_include_directories(OpenIPCPhoneBridgeTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${FFMPEG_INCLUDE_DIR}"
    )
    target_link_libraries(OpenIPCPhoneBridgeTests PRIVATE
        Qt6::Core Qt6::Gui Qt6::Network
        "${AVCODEC_LIBRARY}" "${AVUTIL_LIBRARY}" "${SWSCALE_LIBRARY}"
    )
    if (WIN32)
        target_compile_definitions(OpenIPCPhoneBridgeTests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    endif()
    get_filename_component(QT_CMAKE_DIR "${Qt6_DIR}" ABSOLUTE)
    get_filename_component(QT_LIB_CMAKE_DIR "${QT_CMAKE_DIR}" DIRECTORY)
    get_filename_component(QT_LIB_DIR "${QT_LIB_CMAKE_DIR}" DIRECTORY)
    get_filename_component(QT_ROOT_DIR "${QT_LIB_DIR}" DIRECTORY)
    get_filename_component(COMPILER_BIN_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
    set(TEST_RUNTIME_PATH "${QT_ROOT_DIR}/bin;${FFMPEG_ROOT}/bin;${COMPILER_BIN_DIR}")
    add_test(NAME receiver_matrix COMMAND ${CMAKE_COMMAND} -E env
        "PATH=${TEST_RUNTIME_PATH}"
        "FFMPEG_BIN=${FFMPEG_ROOT}/bin/ffmpeg.exe"
        "AUDIT_EVIDENCE=${CMAKE_BINARY_DIR}/audit/receiver-matrix.jsonl"
        $<TARGET_FILE:OpenIPCPhoneBridgeTests>
    )
    set_tests_properties(receiver_matrix PROPERTIES
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
    )
endif()
