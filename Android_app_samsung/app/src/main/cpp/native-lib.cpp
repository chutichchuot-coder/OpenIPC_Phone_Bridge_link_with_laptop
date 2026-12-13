#include <jni.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <random>
#include <vector>

namespace {
constexpr size_t kMaxRtpPayload = 1200;
int g_socket = -1;
sockaddr_in g_destination{};
std::mutex g_mutex;
uint16_t g_sequence = 0;
uint32_t g_ssrc = 0;

void write16(uint8_t* target, uint16_t value) {
    target[0] = static_cast<uint8_t>(value >> 8);
    target[1] = static_cast<uint8_t>(value & 0xff);
}

void write32(uint8_t* target, uint32_t value) {
    target[0] = static_cast<uint8_t>(value >> 24);
    target[1] = static_cast<uint8_t>((value >> 16) & 0xff);
    target[2] = static_cast<uint8_t>((value >> 8) & 0xff);
    target[3] = static_cast<uint8_t>(value & 0xff);
}

bool send_packet(const uint8_t* payload, size_t payload_size, uint32_t timestamp, bool marker) {
    if (g_socket < 0 || payload_size > kMaxRtpPayload) return false;
    uint8_t packet[12 + kMaxRtpPayload]{};
    packet[0] = 0x80;
    packet[1] = static_cast<uint8_t>(96 | (marker ? 0x80 : 0));
    write16(packet + 2, g_sequence++);
    write32(packet + 4, timestamp);
    write32(packet + 8, g_ssrc);
    std::memcpy(packet + 12, payload, payload_size);
    const auto result = sendto(g_socket, packet, 12 + payload_size, 0,
                               reinterpret_cast<const sockaddr*>(&g_destination), sizeof(g_destination));
    return result == static_cast<ssize_t>(12 + payload_size);
}

bool send_nal(const uint8_t* nal, size_t size, uint32_t timestamp, bool marker) {
    if (size == 0) return true;
    if (size <= kMaxRtpPayload) return send_packet(nal, size, timestamp, marker);

    const uint8_t nal_header = nal[0];
    const uint8_t fu_indicator = static_cast<uint8_t>((nal_header & 0xe0) | 28);
    const uint8_t nal_type = nal_header & 0x1f;
    size_t offset = 1;
    bool first = true;
    while (offset < size) {
        const size_t chunk = std::min(kMaxRtpPayload - 2, size - offset);
        uint8_t payload[kMaxRtpPayload]{};
        payload[0] = fu_indicator;
        payload[1] = static_cast<uint8_t>(nal_type | (first ? 0x80 : 0));
        const bool last = offset + chunk == size;
        if (last) payload[1] |= 0x40;
        std::memcpy(payload + 2, nal + offset, chunk);
        if (!send_packet(payload, chunk + 2, timestamp, marker && last)) return false;
        offset += chunk;
        first = false;
    }
    return true;
}

void find_nals(const uint8_t* data, size_t length, std::vector<std::pair<const uint8_t*, size_t>>& output) {
    auto start_code = [&](size_t at, size_t& code_size) -> bool {
        if (at + 3 <= length && data[at] == 0 && data[at + 1] == 0 && data[at + 2] == 1) {
            code_size = 3;
            return true;
        }
        if (at + 4 <= length && data[at] == 0 && data[at + 1] == 0 && data[at + 2] == 0 && data[at + 3] == 1) {
            code_size = 4;
            return true;
        }
        return false;
    };

    size_t cursor = 0;
    size_t code = 0;
    while (cursor < length && !start_code(cursor, code)) ++cursor;
    if (cursor == length) {
        // MediaCodec may return AVCDecoderConfigurationRecord or AVCC
        // length-prefixed NAL units instead of Annex-B start codes.
        if (length >= 6 && data[0] == 1) {
            size_t at = 5;
            const size_t sps_count = data[5] & 0x1f;
            for (size_t i = 0; i < sps_count && at + 2 <= length; ++i) {
                const size_t size = (static_cast<size_t>(data[at]) << 8) | data[at + 1];
                at += 2;
                if (size == 0 || at + size > length) return;
                output.emplace_back(data + at, size);
                at += size;
            }
            if (at >= length) return;
            const size_t pps_count = data[at++];
            for (size_t i = 0; i < pps_count && at + 2 <= length; ++i) {
                const size_t size = (static_cast<size_t>(data[at]) << 8) | data[at + 1];
                at += 2;
                if (size == 0 || at + size > length) return;
                output.emplace_back(data + at, size);
                at += size;
            }
            return;
        }
        size_t at = 0;
        while (at + 4 <= length) {
            const size_t size = (static_cast<size_t>(data[at]) << 24) |
                                (static_cast<size_t>(data[at + 1]) << 16) |
                                (static_cast<size_t>(data[at + 2]) << 8) |
                                data[at + 3];
            at += 4;
            if (size == 0 || at + size > length) {
                output.clear();
                break;
            }
            output.emplace_back(data + at, size);
            at += size;
        }
        if (output.empty() && length) output.emplace_back(data, length);
        return;
    }
    while (cursor < length) {
        if (!start_code(cursor, code)) break;
        const size_t begin = cursor + code;
        size_t next = begin;
        size_t next_code = 0;
        while (next < length && !start_code(next, next_code)) ++next;
        if (next > begin) output.emplace_back(data + begin, next - begin);
        cursor = next;
    }
}
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_openipc_phonebridge_samsung_NativeBridge_start(JNIEnv* env, jclass, jstring host, jint port) {
    std::lock_guard lock(g_mutex);
    if (host == nullptr || port < 1 || port > 65535) return JNI_FALSE;
    if (g_socket >= 0) close(g_socket);
    g_socket = socket(AF_INET, SOCK_DGRAM, 0);
    if (g_socket < 0) return JNI_FALSE;
    std::memset(&g_destination, 0, sizeof(g_destination));
    g_destination.sin_family = AF_INET;
    g_destination.sin_port = htons(static_cast<uint16_t>(port));
    const char* host_chars = env->GetStringUTFChars(host, nullptr);
    if (host_chars == nullptr) {
        close(g_socket);
        g_socket = -1;
        return JNI_FALSE;
    }
    const bool valid = inet_pton(AF_INET, host_chars, &g_destination.sin_addr) == 1;
    env->ReleaseStringUTFChars(host, host_chars);
    if (!valid) {
        close(g_socket);
        g_socket = -1;
        return JNI_FALSE;
    }
    g_sequence = 1;
    std::random_device random;
    g_ssrc = random();
    return JNI_TRUE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_openipc_phonebridge_samsung_NativeBridge_sendAccessUnit(JNIEnv* env, jclass, jbyteArray array,
                                                          jint offset, jint length, jlong pts_us,
                                                          jboolean) {
    std::lock_guard lock(g_mutex);
    if (g_socket < 0 || array == nullptr || offset < 0 || length <= 0) return JNI_FALSE;
    jsize total = env->GetArrayLength(array);
    if (offset > total || length > total - offset) return JNI_FALSE;
    auto* bytes = reinterpret_cast<const uint8_t*>(env->GetByteArrayElements(array, nullptr));
    if (!bytes) return JNI_FALSE;
    std::vector<std::pair<const uint8_t*, size_t>> nals;
    find_nals(bytes + offset, static_cast<size_t>(length), nals);
    const uint32_t timestamp = static_cast<uint32_t>((pts_us * 90) / 1000);
    bool ok = true;
    for (size_t index = 0; index < nals.size(); ++index) {
        ok = send_nal(nals[index].first, nals[index].second, timestamp, index + 1 == nals.size()) && ok;
    }
    env->ReleaseByteArrayElements(array, reinterpret_cast<jbyte*>(const_cast<uint8_t*>(bytes)), JNI_ABORT);
    return ok ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_openipc_phonebridge_samsung_NativeBridge_stop(JNIEnv*, jclass) {
    std::lock_guard lock(g_mutex);
    if (g_socket >= 0) close(g_socket);
    g_socket = -1;
}
