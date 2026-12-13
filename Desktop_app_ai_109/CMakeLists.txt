cmake_minimum_required(VERSION 3.24)
project(OpenIPCPhoneBridgeYolo VERSION 1.0.9 LANGUAGES CXX)

include(CTest)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Network)
find_package(OpenCV 4.10 REQUIRED COMPONENTS core imgproc dnn)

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

set(DESKTOP_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../desktop_app_nhan")

qt_add_executable(OpenIPCPhoneBridgeYolo
    src/main.cpp
    src/HardwareInfo.cpp
    src/HardwareInfo.hpp
    src/PersonDetector.cpp
    src/PersonDetector.hpp
    "${DESKTOP_SOURCE_DIR}/src/BridgeReceiver.cpp"
    "${DESKTOP_SOURCE_DIR}/src/BridgeReceiver.hpp"
    "${DESKTOP_SOURCE_DIR}/src/FrameProvider.cpp"
    "${DESKTOP_SOURCE_DIR}/src/FrameProvider.hpp"
)

qt_add_qml_module(OpenIPCPhoneBridgeYolo
    URI OpenIPCPhoneBridge
    VERSION 1.0
    QML_FILES qml/Main.qml
)

target_include_directories(OpenIPCPhoneBridgeYolo PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${DESKTOP_SOURCE_DIR}/src"
    "${FFMPEG_INCLUDE_DIR}"
    ${OpenCV_INCLUDE_DIRS}
)
target_link_libraries(OpenIPCPhoneBridgeYolo PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Network
    "${AVCODEC_LIBRARY}" "${AVUTIL_LIBRARY}" "${SWSCALE_LIBRARY}"
    ${OpenCV_LIBS}
)

if (WIN32)
    target_compile_definitions(OpenIPCPhoneBridgeYolo PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(OpenIPCPhoneBridgeYolo PRIVATE dxgi advapi32)
endif()

if (BUILD_TESTING)
    add_executable(OpenIPCPhoneBridgeYoloTests
        tests/person_detector_test.cpp
        src/HardwareInfo.cpp
        src/HardwareInfo.hpp
        src/PersonDetector.cpp
        src/PersonDetector.hpp
    )
    target_include_directories(OpenIPCPhoneBridgeYoloTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        ${OpenCV_INCLUDE_DIRS}
    )
    target_link_libraries(OpenIPCPhoneBridgeYoloTests PRIVATE
        Qt6::Core Qt6::Gui
        ${OpenCV_LIBS}
    )
    if (WIN32)
        target_compile_definitions(OpenIPCPhoneBridgeYoloTests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(OpenIPCPhoneBridgeYoloTests PRIVATE dxgi advapi32)
    endif()
    add_test(NAME person_detector_matrix COMMAND OpenIPCPhoneBridgeYoloTests)

    add_executable(OpenIPCPhoneBridgeYoloUltraTests
        tests/person_detector_ultra_test.cpp
        src/HardwareInfo.cpp
        src/HardwareInfo.hpp
        src/PersonDetector.cpp
        src/PersonDetector.hpp
    )
    target_include_directories(OpenIPCPhoneBridgeYoloUltraTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        ${OpenCV_INCLUDE_DIRS}
    )
    target_link_libraries(OpenIPCPhoneBridgeYoloUltraTests PRIVATE
        Qt6::Core Qt6::Gui
        ${OpenCV_LIBS}
    )
    if (WIN32)
        target_compile_definitions(OpenIPCPhoneBridgeYoloUltraTests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(OpenIPCPhoneBridgeYoloUltraTests PRIVATE dxgi advapi32)
    endif()
    add_test(NAME person_detector_ultra_matrix COMMAND OpenIPCPhoneBridgeYoloUltraTests)

    add_executable(OpenIPCPhoneBridgeHardwareTests
        tests/hardware_info_ultra_test.cpp
        src/HardwareInfo.cpp
        src/HardwareInfo.hpp
    )
    target_include_directories(OpenIPCPhoneBridgeHardwareTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        ${OpenCV_INCLUDE_DIRS}
    )
    target_link_libraries(OpenIPCPhoneBridgeHardwareTests PRIVATE
        Qt6::Core
        ${OpenCV_LIBS}
    )
    if (WIN32)
        target_compile_definitions(OpenIPCPhoneBridgeHardwareTests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(OpenIPCPhoneBridgeHardwareTests PRIVATE dxgi advapi32)
    endif()
    add_test(NAME hardware_info_ultra_matrix COMMAND OpenIPCPhoneBridgeHardwareTests)
endif()
