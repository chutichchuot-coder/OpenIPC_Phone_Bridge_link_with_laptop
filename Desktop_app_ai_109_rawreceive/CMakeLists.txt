cmake_minimum_required(VERSION 3.24)
project(OpenIPCPhoneBridgeRawReceive VERSION 1.9.0 LANGUAGES CXX)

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

qt_add_executable(OpenIPCPhoneBridgeRawReceive
    src/main.cpp
    src/HardwareInfo.cpp
    src/HardwareInfo.hpp
    src/PersonDetector.cpp
    src/PersonDetector.hpp
    src/BridgeReceiver.cpp
    src/BridgeReceiver.hpp
    src/FrameProvider.cpp
    src/FrameProvider.hpp
)

qt_add_qml_module(OpenIPCPhoneBridgeRawReceive
    URI OpenIPCPhoneBridge
    VERSION 1.0
    QML_FILES qml/Main.qml
)

target_include_directories(OpenIPCPhoneBridgeRawReceive PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${FFMPEG_INCLUDE_DIR}"
    ${OpenCV_INCLUDE_DIRS}
)
target_link_libraries(OpenIPCPhoneBridgeRawReceive PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Network
    "${AVCODEC_LIBRARY}" "${AVUTIL_LIBRARY}" "${SWSCALE_LIBRARY}"
    ${OpenCV_LIBS}
)

if (WIN32)
    target_compile_definitions(OpenIPCPhoneBridgeRawReceive PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(OpenIPCPhoneBridgeRawReceive PRIVATE dxgi advapi32)
endif()

if (BUILD_TESTING)
    add_executable(OpenIPCPhoneBridgeRawReceiveTests
        tests/person_detector_test.cpp
        src/HardwareInfo.cpp
        src/HardwareInfo.hpp
        src/PersonDetector.cpp
        src/PersonDetector.hpp
    )
    target_include_directories(OpenIPCPhoneBridgeRawReceiveTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        ${OpenCV_INCLUDE_DIRS}
    )
    target_link_libraries(OpenIPCPhoneBridgeRawReceiveTests PRIVATE
        Qt6::Core Qt6::Gui
        ${OpenCV_LIBS}
    )
    if (WIN32)
        target_compile_definitions(OpenIPCPhoneBridgeRawReceiveTests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(OpenIPCPhoneBridgeRawReceiveTests PRIVATE dxgi advapi32)
    endif()
    add_test(NAME person_detector_raw_matrix COMMAND OpenIPCPhoneBridgeRawReceiveTests)

    add_executable(OpenIPCPhoneBridgeRawReceiveUltraTests
        tests/person_detector_ultra_test.cpp
        src/HardwareInfo.cpp
        src/HardwareInfo.hpp
        src/PersonDetector.cpp
        src/PersonDetector.hpp
    )
    target_include_directories(OpenIPCPhoneBridgeRawReceiveUltraTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        ${OpenCV_INCLUDE_DIRS}
    )
    target_link_libraries(OpenIPCPhoneBridgeRawReceiveUltraTests PRIVATE
        Qt6::Core Qt6::Gui
        ${OpenCV_LIBS}
    )
    if (WIN32)
        target_compile_definitions(OpenIPCPhoneBridgeRawReceiveUltraTests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(OpenIPCPhoneBridgeRawReceiveUltraTests PRIVATE dxgi advapi32)
    endif()
    add_test(NAME person_detector_raw_ultra_matrix COMMAND OpenIPCPhoneBridgeRawReceiveUltraTests)

    add_executable(OpenIPCPhoneBridgeRawHardwareTests
        tests/hardware_info_ultra_test.cpp
        src/HardwareInfo.cpp
        src/HardwareInfo.hpp
    )
    target_include_directories(OpenIPCPhoneBridgeRawHardwareTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        ${OpenCV_INCLUDE_DIRS}
    )
    target_link_libraries(OpenIPCPhoneBridgeRawHardwareTests PRIVATE
        Qt6::Core
        ${OpenCV_LIBS}
    )
    if (WIN32)
        target_compile_definitions(OpenIPCPhoneBridgeRawHardwareTests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(OpenIPCPhoneBridgeRawHardwareTests PRIVATE dxgi advapi32)
    endif()
    add_test(NAME raw_hardware_info_matrix COMMAND OpenIPCPhoneBridgeRawHardwareTests)

    add_executable(OpenIPCPhoneBridgeRawReceiverTests
        tests/raw_receiver_test.cpp
        src/BridgeReceiver.cpp
        src/BridgeReceiver.hpp
    )
    target_include_directories(OpenIPCPhoneBridgeRawReceiverTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${FFMPEG_INCLUDE_DIR}"
    )
    target_link_libraries(OpenIPCPhoneBridgeRawReceiverTests PRIVATE
        Qt6::Core Qt6::Gui Qt6::Network
        "${AVCODEC_LIBRARY}" "${AVUTIL_LIBRARY}" "${SWSCALE_LIBRARY}"
    )
    if (WIN32)
        target_compile_definitions(OpenIPCPhoneBridgeRawReceiverTests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(OpenIPCPhoneBridgeRawReceiverTests PRIVATE dxgi advapi32)
    endif()
    add_test(NAME raw_receiver_protocol_matrix COMMAND OpenIPCPhoneBridgeRawReceiverTests)
endif()
