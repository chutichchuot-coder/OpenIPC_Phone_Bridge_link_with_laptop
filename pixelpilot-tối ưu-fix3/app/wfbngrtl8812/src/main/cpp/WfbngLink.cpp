#include "WfbngLink.hpp"

#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <android/log.h>
#include <jni.h>

#include "RxFrame.h"
#include "SignalQualityCalculator.h"
#include "TxFrame.h"
#include "devourer/src/RxPacket.h"
#include "libusb.h"
#include "wfb-ng/src/wifibroadcast.hpp"

#include <arpa/inet.h>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <exception>
#include <initializer_list>
#include <iomanip>
#include <iostream>
#include <list>
#include <map>
#include <mutex>
#include <netinet/in.h>
#include <random>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <utility>

#undef TAG
#define TAG "pixelpilot"

std::string generate_random_string(size_t length) {
    const std::string characters = "abcdefghijklmnopqrstuvwxyz";
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> distrib(0, characters.size() - 1);

    std::string result;
    result.reserve(length);
    for (size_t i = 0; i < length; ++i) {
        result += characters[distrib(gen)];
    }
    return result;
}

WfbngLink::WfbngLink(std::string filesDir)
        : current_fd(-1), files_dir(std::move(filesDir)), keyPath(files_dir + "/gs.key"),
          adaptive_link_enabled(true), adaptive_tx_power(30) {
    if (files_dir.empty()) {
        throw std::runtime_error("Android files directory is empty");
    }
    initAgg();
    log = std::make_shared<Logger>(); // routes to logcat under the "devourer" tag
    wifi_driver = std::make_unique<WiFiDriver>(log);
}

void WfbngLink::initAgg() {
    std::lock_guard<std::mutex> lock(agg_mutex);
    std::string client_addr = "127.0.0.1";
    uint64_t epoch = 0;

    uint8_t video_radio_port = 0;
    uint32_t video_channel_id_f = (link_id << 8) + video_radio_port;
    video_channel_id_be = htobe32(video_channel_id_f);
    auto udsName = std::string("my_socket");

    video_aggregator = std::make_unique<AggregatorUDPv4>(client_addr, 5600, keyPath, epoch, video_channel_id_f, 0);

    int mavlink_client_port = 14550;
    uint8_t mavlink_radio_port = 0x10;
    uint32_t mavlink_channel_id_f = (link_id << 8) + mavlink_radio_port;
    mavlink_channel_id_be = htobe32(mavlink_channel_id_f);

    mavlink_aggregator =
        std::make_unique<AggregatorUDPv4>(client_addr, mavlink_client_port, keyPath, epoch, mavlink_channel_id_f, 0);

    int udp_client_port = 8000;
    uint8_t udp_radio_port = wfb_rx_port;
    uint32_t udp_channel_id_f = (link_id << 8) + udp_radio_port;
    udp_channel_id_be = htobe32(udp_channel_id_f);

    udp_aggregator =
        std::make_unique<AggregatorUDPv4>(client_addr, udp_client_port, keyPath, epoch, udp_channel_id_f, 0);
}

int WfbngLink::run(JNIEnv *env, jobject context, jint wifiChannel, jint bw, jint fd) {
    int r;
    libusb_context *ctx = NULL;
    clear_stop_request(fd);
    current_fd = -1;
    txFrame = std::make_shared<TxFrame>();

    r = libusb_set_option(NULL, LIBUSB_OPTION_NO_DEVICE_DISCOVERY);
    r = libusb_init(&ctx);
    if (r < 0) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "Failed to init libusb.");
        return r;
    }

    // Open adapters
    struct libusb_device_handle *dev_handle;
    r = libusb_wrap_sys_device(ctx, (intptr_t)fd, &dev_handle);
    if (r < 0) {
        libusb_exit(ctx);
        return r;
    }

    if (libusb_kernel_driver_active(dev_handle, 0)) {
        r = libusb_detach_kernel_driver(dev_handle, 0);
        __android_log_print(ANDROID_LOG_DEBUG, TAG, "libusb_detach_kernel_driver: %d", r);
    }
    r = libusb_claim_interface(dev_handle, 0);
    if (r < 0) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "libusb_claim_interface failed: %d", r);
        libusb_exit(ctx);
        return r;
    }
    __android_log_print(ANDROID_LOG_DEBUG, TAG, "Creating driver and device for fd=%d", fd);

    devourer::DeviceConfig cfg;
    // TX+RX on the one claimed handle. Jaguar3 (RTL8812EU/8822EU) must know
    // this before InitWrite so the bring-up keeps the RX filters open;
    // Jaguar1 (RTL8812AU) ignores it.
    cfg.rx.enable_with_tx = true;
    // The per-adapter advisory lock defaults to /tmp, which doesn't exist on
    // Android — use this raw APK's files dir (same location as gs.key).
    // The raw build has a different applicationId than the legacy APK; using
    // the legacy package here makes adapter startup fail on a clean install.
    cfg.usb.lock_dir = files_dir;
    // Keep the RX ring on plain heap buffers. The zerocopy dev-mem path
    // (libusb_dev_mem_alloc / USBDEVFS mmap) is unvalidated on Android vendor
    // kernels; if the mmap succeeds but the HCD's zerocopy path is broken,
    // the heap fallback never triggers. Heap is the behavior every working
    // Android build has shipped.
    cfg.usb.rx_zerocopy = false;

    try {
        auto device = wifi_driver->CreateRtlDevice(dev_handle, ctx, nullptr, cfg);
        std::lock_guard<std::mutex> lock(rtl_devices_mutex);
        rtl_devices[fd] = std::move(device);
    } catch (const std::exception &error) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "CreateRtlDevice failed: %s", error.what());
        libusb_release_interface(dev_handle, 0);
        libusb_exit(ctx);
        return -1;
    } catch (...) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "CreateRtlDevice failed with an unknown exception");
        libusb_release_interface(dev_handle, 0);
        libusb_exit(ctx);
        return -1;
    }
    {
        std::lock_guard<std::mutex> lock(rtl_devices_mutex);
        auto device = rtl_devices.find(fd);
        if (device == rtl_devices.end() || !device->second) {
            rtl_devices.erase(fd);
            libusb_release_interface(dev_handle, 0);
            libusb_exit(ctx);
            __android_log_print(ANDROID_LOG_ERROR, TAG, "CreateRtlDevice error");
            return -1;
        }
    }

    if (stop_requested(fd)) {
        __android_log_print(ANDROID_LOG_WARN, TAG, "stop requested for fd=%d before bring-up, aborting", fd);
        std::lock_guard<std::mutex> lock(rtl_devices_mutex);
        rtl_devices.erase(fd);
        libusb_release_interface(dev_handle, 0);
        libusb_exit(ctx);
        return -1;
    }

    uint8_t *video_channel_id_be8 = reinterpret_cast<uint8_t *>(&video_channel_id_be);
    uint8_t *udp_channel_id_be8 = reinterpret_cast<uint8_t *>(&udp_channel_id_be);
    uint8_t *mavlink_channel_id_be8 = reinterpret_cast<uint8_t *>(&mavlink_channel_id_be);

    try {
        auto packetProcessor =
            [this, video_channel_id_be8, mavlink_channel_id_be8, udp_channel_id_be8](const Packet &packet) {
                RxFrame frame(packet.Data);
                if (!frame.IsValidWfbFrame()) {
                    return;
                }
                int8_t rssi[4] = {(int8_t)packet.RxAtrib.rssi[0], (int8_t)packet.RxAtrib.rssi[1], 1, 1};
                uint32_t freq = 0;
                int8_t noise[4] = {1, 1, 1, 1};
                uint8_t antenna[4] = {1, 1, 1, 1};

                std::lock_guard<std::mutex> lock(agg_mutex);
                if (frame.MatchesChannelID(video_channel_id_be8)) {
                    SignalQualityCalculator::get_instance().add_rssi(packet.RxAtrib.rssi[0], packet.RxAtrib.rssi[1]);
                    SignalQualityCalculator::get_instance().add_snr(packet.RxAtrib.snr[0], packet.RxAtrib.snr[1]);

                    video_aggregator->process_packet(packet.Data.data() + sizeof(ieee80211_header),
                                                     packet.Data.size() - sizeof(ieee80211_header) - 4,
                                                     0,
                                                     antenna,
                                                     rssi,
                                                     noise,
                                                     freq,
                                                     0,
                                                     0,
                                                     NULL);
                    if (should_clear_stats) {
                        video_aggregator->clear_stats();
                        should_clear_stats = false;
                    }
                } else if (frame.MatchesChannelID(mavlink_channel_id_be8)) {
                    mavlink_aggregator->process_packet(packet.Data.data() + sizeof(ieee80211_header),
                                                       packet.Data.size() - sizeof(ieee80211_header) - 4,
                                                       0,
                                                       antenna,
                                                       rssi,
                                                       noise,
                                                       freq,
                                                       0,
                                                       0,
                                                       NULL);
                } else if (frame.MatchesChannelID(udp_channel_id_be8)) {
                    udp_aggregator->process_packet(packet.Data.data() + sizeof(ieee80211_header),
                                                   packet.Data.size() - sizeof(ieee80211_header) - 4,
                                                   0,
                                                   antenna,
                                                   rssi,
                                                   noise,
                                                   freq,
                                                   0,
                                                   0,
                                                   NULL);
                }
            };

        // Store the current fd for later TX power updates.
        current_fd = fd;

        std::shared_ptr<IRtlDevice> current_device;
        {
            std::lock_guard<std::mutex> lock(rtl_devices_mutex);
            auto device = rtl_devices.find(fd);
            if (device == rtl_devices.end() || !device->second) {
                throw std::runtime_error("RTL device disappeared during bring-up");
            }
            current_device = device->second;
        }

        // TX-capable bring-up with RX enabled (cfg.rx.enable_with_tx). On
        // Jaguar3 (RTL8812EU/8822EU) this also starts the coex runtime thread
        // that sustained TX needs.
        auto bandWidth = (bw == 20 ? CHANNEL_WIDTH_20 : CHANNEL_WIDTH_40);
        current_device->InitWrite(SelectedChannel{
            .Channel = static_cast<uint8_t>(wifiChannel),
            .ChannelOffset = 0,
            .ChannelWidth = bandWidth,
        });

        if (!usb_tx_thread) {
            std::shared_ptr<TxArgs> args = std::make_shared<TxArgs>();
            args->udp_port = 8001;
            args->link_id = link_id;
            args->keypair = keyPath;
            args->stbc = stbc_enabled;
            args->ldpc = ldpc_enabled;
            args->mcs_index = 0;
            args->vht_mode = false;
            args->short_gi = false;
            args->bandwidth = 20;
            args->k = 1;
            args->n = 5;
            args->radio_port = wfb_tx_port;

            __android_log_print(
                ANDROID_LOG_ERROR, TAG, "radio link ID %d, radio PORT %d", args->link_id, args->radio_port);

            init_thread(usb_tx_thread, [&]() {
                return std::make_unique<std::thread>([this, current_device, args] {
                    try {
                        txFrame->run(current_device.get(), args.get());
                    } catch (const std::exception &error) {
                        __android_log_print(ANDROID_LOG_ERROR, TAG, "usb_transfer thread failed: %s", error.what());
                    } catch (...) {
                        __android_log_print(ANDROID_LOG_ERROR, TAG, "usb_transfer thread failed with an unknown exception");
                    }
                    __android_log_print(ANDROID_LOG_DEBUG, TAG, "usb_transfer thread should terminate");
                });
            });

            if (adaptive_link_enabled) {
                stop_adaptive_link();
                start_link_quality_thread(fd);
            }
        }

        // Blocking RX loop on this thread; devourer pumps the libusb events
        // itself. Returns once StopRxLoop() is called.
        if (stop_requested(fd)) {
            __android_log_print(
                ANDROID_LOG_WARN, TAG, "stop requested for fd=%d during bring-up, not entering the rx loop", fd);
        } else {
            current_device->StartRxLoop(packetProcessor);
        }
    } catch (const std::runtime_error &error) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "runtime_error: %s", error.what());
        txFrame->stop();

        destroy_thread(usb_tx_thread);
        stop_adaptive_link();
        std::shared_ptr<IRtlDevice> dev;
        {
            std::lock_guard<std::mutex> lock(rtl_devices_mutex);
            auto device = rtl_devices.find(fd);
            if (device != rtl_devices.end()) {
                dev = device->second;
            }
        }
        if (dev) {
            dev->Stop();
        }
        {
            std::lock_guard<std::mutex> lock(rtl_devices_mutex);
            rtl_devices.erase(fd);
        }
        current_fd = -1;
        libusb_release_interface(dev_handle, 0);
        libusb_exit(ctx);
        return -1;
    }

    __android_log_print(ANDROID_LOG_DEBUG, TAG, "RX loop exited, releasing...");
    txFrame->stop();

    destroy_thread(usb_tx_thread);
    stop_adaptive_link();

    // Clean shutdown: halt TRX DMA and power the chip down before releasing
    // the USB interface.
    std::shared_ptr<IRtlDevice> dev;
    {
        std::lock_guard<std::mutex> lock(rtl_devices_mutex);
        auto device = rtl_devices.find(fd);
        if (device != rtl_devices.end()) {
            dev = device->second;
        }
    }
    if (dev) {
        dev->Stop();
    }
    {
        std::lock_guard<std::mutex> lock(rtl_devices_mutex);
        rtl_devices.erase(fd);
    }
    current_fd = -1;

    r = libusb_release_interface(dev_handle, 0);
    __android_log_print(ANDROID_LOG_DEBUG, TAG, "libusb_release_interface: %d", r);
    libusb_exit(ctx);
    return 0;
}

void WfbngLink::stop(JNIEnv *env, jobject context, jint fd) {
    // Recorded first, and whether or not the device exists yet: run() may not have got as far
    // as creating it, and StartRxLoop() would clear the flag set below anyway.
    note_stop_requested(fd);
    std::shared_ptr<IRtlDevice> dev;
    {
        std::lock_guard<std::mutex> lock(rtl_devices_mutex);
        auto device = rtl_devices.find(fd);
        if (device != rtl_devices.end()) {
            dev = device->second;
        }
    }
    if (dev) {
        dev->StopRxLoop();
    } else {
        // Happens when the adapter was already gone by the time the stop arrived, e.g. it
        // was unplugged or the hub re-enumerated it. Nothing left to stop.
        __android_log_print(ANDROID_LOG_WARN, TAG, "stop: no rtl device for fd=%d, already gone", fd);
    }
    stop_adaptive_link();
}

//--------------------------------------JAVA bindings--------------------------------------
inline jlong jptr(WfbngLink *wfbngLinkN) { return reinterpret_cast<intptr_t>(wfbngLinkN); }

inline WfbngLink *native(jlong ptr) { return reinterpret_cast<WfbngLink *>(ptr); }

inline std::list<int> toList(JNIEnv *env, jobject list) {
    // Get the class and method IDs for java.util.List and its methods
    jclass listClass = env->GetObjectClass(list);
    jmethodID sizeMethod = env->GetMethodID(listClass, "size", "()I");
    jmethodID getMethod = env->GetMethodID(listClass, "get", "(I)Ljava/lang/Object;");
    // Method ID to get int value from Integer object
    jclass integerClass = env->FindClass("java/lang/Integer");
    jmethodID intValueMethod = env->GetMethodID(integerClass, "intValue", "()I");

    // Get the size of the list
    jint size = env->CallIntMethod(list, sizeMethod);

    // Create a C++ list to store the elements
    std::list<int> res;

    // Iterate over the list and add elements to the C++ list
    for (int i = 0; i < size; ++i) {
        // Get the element at index i
        jobject element = env->CallObjectMethod(list, getMethod, i);
        // Convert the element to int
        jint value = env->CallIntMethod(element, intValueMethod);
        // Add the element to the C++ list
        res.push_back(value);
    }

    return res;
}
extern "C" JNIEXPORT jlong JNICALL Java_com_openipc_wfbngrtl8812_WfbNgLink_nativeInitialize(JNIEnv *env,
                                                                                            jclass clazz,
                                                                                            jobject context,
                                                                                            jstring filesDir) {
    if (filesDir == nullptr) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "nativeInitialize called without an app files directory");
        return 0;
    }
    const char *path = env->GetStringUTFChars(filesDir, nullptr);
    if (path == nullptr || env->ExceptionCheck()) {
        env->ExceptionClear();
        __android_log_print(ANDROID_LOG_ERROR, TAG, "Unable to read the app files directory");
        return 0;
    }
    std::string filesPath(path);
    env->ReleaseStringUTFChars(filesDir, path);
    try {
        auto *p = new WfbngLink(std::move(filesPath));
        return jptr(p);
    } catch (const std::exception &error) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "Unable to initialize WFB-NG: %s", error.what());
    } catch (...) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "Unable to initialize WFB-NG: unknown error");
    }
    return 0;
}

extern "C" JNIEXPORT void JNICALL Java_com_openipc_wfbngrtl8812_WfbNgLink_nativeRun(
    JNIEnv *env, jclass clazz, jlong wfbngLinkN, jobject androidContext, jint wifiChannel, int bandWidth, jint fd) {
    auto *link = native(wfbngLinkN);
    if (link == nullptr) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "nativeRun called with a null WFB-NG link");
        return;
    }
    // Never let a C++ exception escape through a JNI thread boundary: Android
    // terminates the whole process when an uncaught native exception reaches
    // std::terminate. A USB/driver failure should stop this adapter only.
    try {
        link->run(env, androidContext, wifiChannel, bandWidth, fd);
    } catch (const std::exception &error) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "WFB-NG nativeRun failed: %s", error.what());
    } catch (...) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "WFB-NG nativeRun failed with an unknown exception");
    }
}

extern "C" JNIEXPORT void JNICALL Java_com_openipc_wfbngrtl8812_WfbNgLink_nativeStartAdaptivelink(JNIEnv *env,
                                                                                                  jclass clazz,
                                                                                                  jlong wfbngLinkN) {
    auto *link = native(wfbngLinkN);
    if (link == nullptr || link->video_aggregator == nullptr) {
        return;
    }
}

extern "C" JNIEXPORT jint JNICALL Java_com_openipc_pixelpilot_UsbSerialService_nativeGetSignalQuality(JNIEnv *env,
                                                                                                      jclass clazz) {
    return SignalQualityCalculator::get_instance().calculate_signal_quality().quality;
}

extern "C" JNIEXPORT void JNICALL Java_com_openipc_wfbngrtl8812_WfbNgLink_nativeStop(
    JNIEnv *env, jclass clazz, jlong wfbngLinkN, jobject androidContext, jint fd) {
    auto *link = native(wfbngLinkN);
    if (link == nullptr) {
        return;
    }
    try {
        link->stop(env, androidContext, fd);
    } catch (const std::exception &error) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "WFB-NG nativeStop failed: %s", error.what());
    } catch (...) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "WFB-NG nativeStop failed with an unknown exception");
    }
}

float map_range(float value, float inputMin, float inputMax, float outputMin, float outputMax) {
    return outputMin + ((value - inputMin) * (outputMax - outputMin) / (inputMax - inputMin));
}

extern "C" JNIEXPORT void JNICALL Java_com_openipc_wfbngrtl8812_WfbNgLink_nativeCallBack(JNIEnv *env,
                                                                                         jclass clazz,
                                                                                         jobject wfbStatChangedI,
                                                                                         jlong wfbngLinkN) {
    auto *link = native(wfbngLinkN);
    if (link == nullptr || wfbStatChangedI == nullptr) {
        return;
    }
    uint32_t count_p_all = 0;
    uint32_t count_p_dec_err = 0;
    uint32_t count_p_fec_recovered = 0;
    uint32_t count_p_lost = 0;
    uint32_t count_p_bad = 0;
    uint32_t count_p_override = 0;
    uint32_t count_p_outgoing = 0;
    {
        std::lock_guard<std::mutex> lock(link->agg_mutex);
        if (link->video_aggregator == nullptr) {
            return;
        }
        const auto &aggregator = *link->video_aggregator;
        count_p_all = aggregator.count_p_all;
        count_p_dec_err = aggregator.count_p_dec_err;
        count_p_fec_recovered = aggregator.count_p_fec_recovered;
        count_p_lost = aggregator.count_p_lost;
        count_p_bad = aggregator.count_p_bad;
        count_p_override = aggregator.count_p_override;
        count_p_outgoing = aggregator.count_p_outgoing;
    }
    jclass jClassExtendsIWfbStatChangedI = env->GetObjectClass(wfbStatChangedI);
    if (jClassExtendsIWfbStatChangedI == nullptr) {
        return;
    }
    jclass jcStats = env->FindClass("com/openipc/wfbngrtl8812/WfbNGStats");
    if (jcStats == nullptr) {
        return;
    }
    jmethodID jcStatsConstructor = env->GetMethodID(jcStats, "<init>", "(IIIIIIIII)V");
    if (jcStatsConstructor == nullptr) {
        return;
    }
    SignalQualityCalculator::get_instance().add_fec_data(
        count_p_all, count_p_fec_recovered, count_p_lost);

    auto quality = SignalQualityCalculator::get_instance().calculate_signal_quality();
    uint32_t avg_rssi_int = round(map_range(quality.quality, -1024.f, 1024.f, 0.f, 100.f));

    auto stats = env->NewObject(jcStats,
                                jcStatsConstructor,
                                (jint)count_p_all,
                                (jint)count_p_dec_err,
                                (jint)(count_p_all - count_p_dec_err),
                                (jint)count_p_fec_recovered,
                                (jint)count_p_lost,
                                (jint)count_p_bad,
                                (jint)count_p_override,
                                (jint)count_p_outgoing,
                                (jint)avg_rssi_int);
    if (stats == nullptr) {
        return;
    }
    jmethodID onStatsChanged = env->GetMethodID(
        jClassExtendsIWfbStatChangedI, "onWfbNgStatsChanged", "(Lcom/openipc/wfbngrtl8812/WfbNGStats;)V");
    if (onStatsChanged == nullptr) {
        return;
    }
    env->CallVoidMethod(wfbStatChangedI, onStatsChanged, stats);
    if (env->ExceptionCheck()) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "WFB-NG stats callback raised a Java exception");
        env->ExceptionClear();
    }
    {
        std::lock_guard<std::mutex> lock(link->agg_mutex);
        link->should_clear_stats = true;
    }
}

extern "C" JNIEXPORT void JNICALL Java_com_openipc_wfbngrtl8812_WfbNgLink_nativeRefreshKey(JNIEnv *env,
                                                                                           jclass clazz,
                                                                                           jlong wfbngLinkN) {
    auto *link = native(wfbngLinkN);
    if (link == nullptr) {
        return;
    }
    try {
        link->initAgg();
    } catch (const std::exception &error) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "WFB-NG key refresh failed: %s", error.what());
    } catch (...) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "WFB-NG key refresh failed with an unknown exception");
    }
}

// Modified start_link_quality_thread: use adaptive_link_enabled and adaptive_tx_power
void WfbngLink::start_link_quality_thread(int fd) {
    auto thread_func = [this, fd]() {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        const char *ip = "10.5.0.10";
        int port = 9999;
        int sockfd;
        struct sockaddr_in server_addr;
        // Create UDP socket
        if ((sockfd = socket(AF_INET, SOCK_DGRAM, 0)) < 0) {
            __android_log_print(ANDROID_LOG_ERROR, TAG, "Socket creation failed");
            return;
        }
        int opt = 1;
        setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
        memset(&server_addr, 0, sizeof(server_addr));
        server_addr.sin_family = AF_INET;
        server_addr.sin_port = htons(port);
        if (inet_pton(AF_INET, ip, &server_addr.sin_addr) <= 0) {
            __android_log_print(ANDROID_LOG_ERROR, TAG, "Invalid IP address");
            close(sockfd);
            return;
        }

        while (!this->adaptive_link_should_stop) {
            auto quality = SignalQualityCalculator::get_instance().calculate_signal_quality();
#if defined(ANDROID_DEBUG_RSSI) || true
            __android_log_print(ANDROID_LOG_WARN, TAG, "quality %d", quality.quality);
#endif
            time_t currentEpoch = time(nullptr);
            const auto map_range =
                [](double value, double inputMin, double inputMax, double outputMin, double outputMax) {
                    return outputMin + ((value - inputMin) * (outputMax - outputMin) / (inputMax - inputMin));
                };
            // map to 1000..2000
            quality.quality = map_range(quality.quality, -1024, 1024, 1000, 2000);
            {
                uint32_t len;
                char message[100];

                /**
                     1741491090:1602:1602:1:0:-70:24:num_ants:pnlt:fec_change:code

                     <gs_time>:<link_score>:<link_score>:<fec>:<lost>:<rssi_dB>:<snr_dB>:<num_ants>:<noise_penalty>:<fec_change>:<idr_request_code>

                    gs_time: gs clock
                    link_score: 1000 - 2000 sent twice (already including any penalty)
                    link_score: 1000 - 2000 sent twice (already including any penalty)
                    fec: instantaneus fec_rec (only used by old fec_rec_pntly now disabled by default)
                    lost: instantaneus lost (not used)
                    rssi_dB:  best antenna rssi (for osd)
                    snr_dB: best antenna snr_dB (for osd)
                    num_ants: number of gs antennas (for osd)
                    noise_penalty: penalty deducted from score due to noise (for osd)
                    fec_change: int from 0 to 5 : how much to alter fec based on noise
                    optional idr_request_code:  4 char unique code to request 1 keyframe (no need to send special extra
                   packets)
                 */

                // Use the new public FEC threshold values
                if (quality.lost_last_second > fec_lost_to_5) {
                    fec.bump(5); // Bump to FEC 5
                } else if (quality.recovered_last_second > fec_recovered_to_4) {
                    fec.bump(4); // Bump to FEC 4
                } else if (quality.recovered_last_second > fec_recovered_to_3) {
                    fec.bump(3); // Bump to FEC 3
                } else if (quality.recovered_last_second > fec_recovered_to_2) {
                    fec.bump(2); // Bump to FEC 2
                } else if (quality.recovered_last_second > fec_recovered_to_1) {
                    fec.bump(1); // Bump to FEC 1
                }

                snprintf(message + sizeof(len),
                         sizeof(message) - sizeof(len),
                         "%ld:%d:%d:%d:%d:%d:%f:0:-1:%d:%s\n",
                         static_cast<long>(currentEpoch),
                         quality.quality,
                         quality.quality,
                         quality.recovered_last_second,
                         quality.lost_last_second,
                         quality.quality,
                         quality.snr,
                         fec.value(),
                         quality.idr_code.c_str());
                len = strlen(message + sizeof(len));
                len = htonl(len);
                memcpy(message, &len, sizeof(len));
                __android_log_print(ANDROID_LOG_ERROR, TAG, " message %s", message + 4);
                ssize_t sent = sendto(sockfd,
                                      message,
                                      strlen(message + sizeof(len)) + sizeof(len),
                                      0,
                                      (struct sockaddr *)&server_addr,
                                      sizeof(server_addr));
                if (sent < 0) {
                    __android_log_print(ANDROID_LOG_ERROR, TAG, "Failed to send message");
                    break;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        close(sockfd);
        this->adaptive_link_should_stop = false;
    };

    init_thread(link_quality_thread, [=]() { return std::make_unique<std::thread>(thread_func); });
    std::shared_ptr<IRtlDevice> device;
    {
        std::lock_guard<std::mutex> lock(rtl_devices_mutex);
        auto it = rtl_devices.find(fd);
        if (it != rtl_devices.end()) {
            device = it->second;
        }
    }
    if (device) {
        device->SetTxPower(adaptive_tx_power);
    }
}

extern "C" JNIEXPORT void JNICALL Java_com_openipc_wfbngrtl8812_WfbNgLink_nativeSetAdaptiveLinkEnabled(
    JNIEnv *env, jclass clazz, jlong wfbngLinkN, jboolean enabled) {
    WfbngLink *link = native(wfbngLinkN);
    if (link == nullptr) return;
    bool wasEnabled = link->adaptive_link_enabled;
    link->adaptive_link_enabled = enabled;
    // If we are enabling adaptive mode (and it was previously disabled)
    if (enabled && !wasEnabled) {
        link->stop_adaptive_link();
        if (link->current_fd != -1) {
            // If a previous adaptive thread exists, join it first.
            // Restart the adaptive (link quality) thread.
            link->start_link_quality_thread(link->current_fd);
        }
    }
    // When disabling, wait for the thread to exit (if running).
    if (!enabled && wasEnabled) {
        link->stop_adaptive_link();
    }
}

extern "C" JNIEXPORT void JNICALL Java_com_openipc_wfbngrtl8812_WfbNgLink_nativeSetTxPower(JNIEnv *env,
                                                                                           jclass clazz,
                                                                                           jlong wfbngLinkN,
                                                                                           jint power) {
    WfbngLink *link = native(wfbngLinkN);
    if (link == nullptr) return;
    if (link->adaptive_tx_power == power) return;

    link->adaptive_tx_power = power;
    std::shared_ptr<IRtlDevice> device;
    if (link->current_fd != -1) {
        std::lock_guard<std::mutex> lock(link->rtl_devices_mutex);
        auto it = link->rtl_devices.find(link->current_fd.load());
        if (it != link->rtl_devices.end()) {
            device = it->second;
        }
    }
    if (device) {
        device->SetTxPower(power);
    }
    // If adaptive mode is enabled and the adaptive thread is not running, restart it.
    if (link->adaptive_link_enabled) {
        link->stop_adaptive_link();
        if (link->current_fd != -1) {
            link->start_link_quality_thread(link->current_fd);
        }
    }
}

extern "C" JNIEXPORT void JNICALL Java_com_openipc_wfbngrtl8812_WfbNgLink_nativeSetUseFec(JNIEnv *env,
                                                                                          jclass clazz,
                                                                                          jlong wfbngLinkN,
                                                                                          jint use) {
    WfbngLink *link = native(wfbngLinkN);
    if (link == nullptr) return;
    link->fec.setEnabled(use);
}

extern "C" JNIEXPORT void JNICALL Java_com_openipc_wfbngrtl8812_WfbNgLink_nativeSetUseLdpc(JNIEnv *env,
                                                                                           jclass clazz,
                                                                                           jlong wfbngLinkN,
                                                                                           jint use) {
    WfbngLink *link = native(wfbngLinkN);
    if (link == nullptr) return;
    link->ldpc_enabled = (use != 0);
}

extern "C" JNIEXPORT void JNICALL Java_com_openipc_wfbngrtl8812_WfbNgLink_nativeSetUseStbc(JNIEnv *env,
                                                                                           jclass clazz,
                                                                                           jlong wfbngLinkN,
                                                                                           jint use) {
    WfbngLink *link = native(wfbngLinkN);
    if (link == nullptr) return;
    link->stbc_enabled = (use != 0);
}

extern "C" JNIEXPORT void JNICALL Java_com_openipc_wfbngrtl8812_WfbNgLink_nativeSetFecThresholds(
    JNIEnv *env, jclass clazz, jlong nativeInstance, jint lostTo5, jint recTo4, jint recTo3, jint recTo2, jint recTo1) {
    WfbngLink *link = reinterpret_cast<WfbngLink *>(nativeInstance);
    if (!link) return;
    link->fec_lost_to_5 = lostTo5;
    link->fec_recovered_to_4 = recTo4;
    link->fec_recovered_to_3 = recTo3;
    link->fec_recovered_to_2 = recTo2;
    link->fec_recovered_to_1 = recTo1;
}
