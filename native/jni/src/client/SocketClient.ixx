module;
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>
#include <mutex>
#include <new>
#include <string>
#include <vector>
#include <json.hpp>
export module client.SocketClient;
import net.socket.SocketConnection;
import stream.SocketStream;
import stream.DataInputStream;
import stream.OutputStream;
import buffer.FrameBuffer;
import net.Package;
import net.Command;
import codec.JpegCodec;
import util.Logger;

using std::string;

export enum class FrameStatus {
    RECEIVED,   // 收到新帧
    EMPTY,      // 暂无新帧，继续保持上一帧
    CLOSED,     // 目标窗口已关闭或共享已停止，控制端应退出
    ERROR       // 连接异常/协议错误
};

export class SocketClient {
    SocketConnection conn;
    std::mutex mtx;
    // 只保护 socket 写入；CONTROL 在等待帧响应期间也能立即发出
    std::mutex writeMtx;
    std::atomic<bool> running{false};
    JpegDecoder jpegDecoder;
    std::vector<uint8_t> compressed;

    static void encodeHwnd(const int64_t hwnd, uint8_t out[8]) {
        uint64_t v = static_cast<uint64_t>(hwnd);
        if constexpr (std::endian::native == std::endian::little) {
            v = std::byteswap(v);
        }
        std::memcpy(out, &v, sizeof(v));
    }

    static uint32_t decodeU32BE(const uint8_t bytes[4]) {
        uint32_t v = 0;
        std::memcpy(&v, bytes, sizeof(v));
        if constexpr (std::endian::native == std::endian::little) {
            v = std::byteswap(v);
        }
        return v;
    }

    bool sendPackage(DataInputStream& in) {
        std::lock_guard lock(writeMtx);
        uint8_t buf[4096];
        while (in.available() > 0) {
            const int64_t n = in.read(buf, sizeof(buf));
            if (n <= 0) return false;
            if (conn.outputStream().write(buf, static_cast<size_t>(n)) != n) return false;
        }
        return true;
    }

    void abortConnection() {
        Log::error("SocketClient: aborting connection");
        conn.close();
        running.store(false, std::memory_order_release);
    }

    // 调用方需持有 mtx
    bool exchange(const Command cmd, uint8_t* payload, const size_t payloadLen, string& body) {
        DataInputStream req = PackageEncoder::encodePackage(cmd, payload, payloadLen);
        if (!sendPackage(req)) {
            Log::error("Failed to send package: %d", static_cast<int>(cmd));
            abortConnection();
            return false;
        }

        Package pkg = PackageDecoder::decodePackage(conn.inputStream());
        if (!pkg.dataInput) {
            abortConnection();
            return false;
        }
        if (pkg.cmd != cmd) {
            Log::error("Unexpected response cmd: %d", static_cast<int>(pkg.cmd));
            abortConnection();
            return false;
        }

        body.resize(static_cast<size_t>(pkg.pkgLen));
        if (pkg.pkgLen > 0 &&
            !pkg.dataInput->readExact(reinterpret_cast<uint8_t*>(body.data()), body.size())) {
            Log::error("Failed to read package body");
            abortConnection();
            return false;
        }
        return true;
    }

    static bool parseResult(const string& body) {
        return body.size() == 1 && static_cast<uint8_t>(body[0]) == 0;
    }

public:
    SocketClient(const string& host, const uint16_t port): conn(host, port) {}
    SocketClient(const SocketClient&) = delete;
    SocketClient& operator=(const SocketClient&) = delete;

    ~SocketClient() {
        stop();
    }

    bool start() {
        std::lock_guard lock(mtx);
        if (running.load(std::memory_order_acquire)) return true;
        if (!conn.connect()) return false;
        running.store(true, std::memory_order_release);
        return true;
    }

    bool stop() {
        std::lock_guard lock(mtx);
        if (!running.load(std::memory_order_acquire)) return true;

        DataInputStream closePkg = PackageEncoder::encodePackage(Command::CLOSE, nullptr, 0);
        const bool sent = sendPackage(closePkg);
        conn.close();
        running.store(false, std::memory_order_release);
        return sent;
    }

    bool isRunning() {
        return running.load(std::memory_order_acquire);
    }

    // 发送控制指令（无回执，不等待帧响应，任意线程可调用）
    bool sendControl(const string& json) {
        if (!running.load(std::memory_order_acquire)) return false;
        if (json.empty() || json.size() > 4096) return false;

        DataInputStream pkg = PackageEncoder::encodePackage(
            Command::CONTROL,
            reinterpret_cast<uint8_t*>(const_cast<char*>(json.data())),
            json.size());
        if (!sendPackage(pkg)) {
            Log::error("Failed to send CONTROL package");
            return false;
        }
        return true;
    }

    string listWindows() {
        std::lock_guard lock(mtx);
        string body;
        if (!exchange(Command::REQUEST_HWND_LIST, nullptr, 0, body)) return {};
        return body;
    }

    string queryWindow(const int64_t hwnd) {
        std::lock_guard lock(mtx);
        uint8_t payload[8];
        encodeHwnd(hwnd, payload);
        string body;
        if (!exchange(Command::QUERY_HWND, payload, sizeof(payload), body)) return {};
        return body;
    }

    string queryActive(const int64_t hwnd) {
        std::lock_guard lock(mtx);
        uint8_t payload[8];
        encodeHwnd(hwnd, payload);
        string body;
        if (!exchange(Command::QUERY_ACTIVE, payload, sizeof(payload), body)) return {};
        return body;
    }

    bool startWindowCast(const int64_t hwnd) {
        std::lock_guard lock(mtx);
        uint8_t payload[8];
        encodeHwnd(hwnd, payload);
        string body;
        if (!exchange(Command::START_WINDOW_CAST, payload, sizeof(payload), body)) return false;
        return parseResult(body);
    }

    bool stopWindowCast(const int64_t hwnd) {
        std::lock_guard lock(mtx);
        uint8_t payload[8];
        encodeHwnd(hwnd, payload);
        string body;
        if (!exchange(Command::STOP_WINDOW_CAST, payload, sizeof(payload), body)) return false;
        return parseResult(body);
    }

    FrameStatus requestFrame(const int64_t hwnd, FrameBuffer& fb) {
        std::lock_guard lock(mtx);
        if (!running.load(std::memory_order_acquire)) return FrameStatus::ERROR;

        uint8_t payload[8];
        encodeHwnd(hwnd, payload);
        DataInputStream req = PackageEncoder::encodePackage(Command::REQUEST_FRAME, payload, sizeof(payload));
        if (!sendPackage(req)) {
            Log::error("Failed to send package: %d", static_cast<int>(Command::REQUEST_FRAME));
            abortConnection();
            return FrameStatus::ERROR;
        }

        Package pkg = PackageDecoder::decodePackage(conn.inputStream());
        if (!pkg.dataInput) {
            Log::error("requestFrame: failed to decode response package");
            abortConnection();
            return FrameStatus::ERROR;
        }
        if (pkg.cmd != Command::REQUEST_FRAME || pkg.pkgLen < 4) {
            Log::error("requestFrame: unexpected response cmd=%d pkgLen=%d",
                       static_cast<int>(pkg.cmd), pkg.pkgLen);
            abortConnection();
            return FrameStatus::ERROR;
        }
        DataInputStream& in = *pkg.dataInput;

        // 响应体：[4字节大端json长度][json][帧像素]
        uint8_t lenBytes[4];
        if (!in.readExact(lenBytes, sizeof(lenBytes))) {
            Log::error("requestFrame: failed to read json length");
            abortConnection();
            return FrameStatus::ERROR;
        }
        const uint32_t jsonLen = decodeU32BE(lenBytes);
        if (static_cast<int64_t>(jsonLen) > pkg.pkgLen - 4 || jsonLen > 65536u) {
            Log::error("requestFrame: invalid json length %u (pkgLen=%d)", jsonLen, pkg.pkgLen);
            abortConnection();
            return FrameStatus::ERROR;
        }

        string jsonStr(jsonLen, '\0');
        if (jsonLen > 0 && !in.readExact(reinterpret_cast<uint8_t*>(jsonStr.data()), jsonLen)) {
            Log::error("requestFrame: failed to read json header");
            abortConnection();
            return FrameStatus::ERROR;
        }

        int64_t width = 0;
        int64_t height = 0;
        int64_t size = 0;
        bool closed = false;
        string format = "raw";
        bool parsed = false;
        try {
            const nlohmann::json header = nlohmann::json::parse(jsonStr);
            if (header.is_object()) {
                closed = header.value("closed", false);
                format = header.value("format", string("raw"));
                width = header.at("width").get<int64_t>();
                height = header.at("height").get<int64_t>();
                size = header.at("size").get<int64_t>();
                parsed = true;
            }
        } catch (const std::exception& e) {
            Log::error("requestFrame: failed to parse json: %s", e.what());
            parsed = false;
        }
        if (!parsed || width < 0 || height < 0 || size < 0) {
            Log::error("requestFrame: invalid header width=%lld height=%lld size=%lld json=%s",
                       width, height, size, jsonStr.c_str());
            abortConnection();
            return FrameStatus::ERROR;
        }

        if (closed) {
            return FrameStatus::CLOSED;
        }

        const int64_t remaining = static_cast<int64_t>(pkg.pkgLen) - 4 - static_cast<int64_t>(jsonLen);
        if (size != remaining) {
            Log::error("requestFrame: size mismatch, header size=%lld remaining=%lld",
                       size, remaining);
            abortConnection();
            return FrameStatus::ERROR;
        }

        if (size == 0) {
            // 空帧：{width:0, height:0, size:0}，无像素数据
            if (width != 0 || height != 0) {
                Log::error("requestFrame: empty frame with non-zero dims %dx%d", width, height);
                abortConnection();
                return FrameStatus::ERROR;
            }
            return FrameStatus::EMPTY;
        }

        constexpr int64_t intMax = std::numeric_limits<int>::max();
        if (width == 0 || height == 0 || width > intMax || height > intMax) {
            Log::error("requestFrame: invalid frame dims %lldx%lld", width, height);
            abortConnection();
            return FrameStatus::ERROR;
        }
        const int64_t pixels = width * height;
        if (pixels > intMax / 4) {
            Log::error("requestFrame: frame too large %lldx%lld", width, height);
            abortConnection();
            return FrameStatus::ERROR;
        }

        if (format == "jpeg") {
            compressed.resize(static_cast<size_t>(size));
            if (!in.readExact(compressed.data(), compressed.size())) {
                Log::error("requestFrame: failed to read %lld bytes of jpeg data", size);
                abortConnection();
                return FrameStatus::ERROR;
            }

            int jpegWidth = 0, jpegHeight = 0;
            if (!jpegDecoder.isValid() ||
                !jpegDecoder.readSize(compressed.data(), compressed.size(), jpegWidth, jpegHeight) ||
                jpegWidth != width || jpegHeight != height) {
                Log::error("requestFrame: invalid jpeg (%dx%d, expected %dx%d)%s%s",
                           jpegWidth, jpegHeight, static_cast<int>(width), static_cast<int>(height),
                           jpegDecoder.isValid() ? ": " : "",
                           jpegDecoder.isValid() ? jpegDecoder.lastError() : "decoder not initialized");
                abortConnection();
                return FrameStatus::ERROR;
            }

            try {
                if (fb.width != static_cast<int>(width) || fb.height != static_cast<int>(height)) {
                    fb.resize(static_cast<int>(width), static_cast<int>(height));
                }
            } catch (const std::bad_alloc&) {
                Log::error("requestFrame: failed to allocate frame buffer %lldx%lld", width, height);
                abortConnection();
                return FrameStatus::ERROR;
            }

            if (!jpegDecoder.decode(compressed.data(), compressed.size(),
                                    fb.getBuffer(), fb.width, fb.height)) {
                Log::error("requestFrame: jpeg decode failed: %s", jpegDecoder.lastError());
                abortConnection();
                return FrameStatus::ERROR;
            }
            return FrameStatus::RECEIVED;
        }

        if (format != "raw") {
            Log::error("requestFrame: unknown frame format: %s", format.c_str());
            abortConnection();
            return FrameStatus::ERROR;
        }

        if (pixels * 4 != size) {
            Log::error("requestFrame: pixel data mismatch %lldx%lld size=%lld", width, height, size);
            abortConnection();
            return FrameStatus::ERROR;
        }

        try {
            if (fb.width != static_cast<int>(width) || fb.height != static_cast<int>(height)) {
                fb.resize(static_cast<int>(width), static_cast<int>(height));
            }
        } catch (const std::bad_alloc&) {
            Log::error("requestFrame: failed to allocate frame buffer %lldx%lld", width, height);
            abortConnection();
            return FrameStatus::ERROR;
        }

        if (!in.readExact(fb.getBuffer(), static_cast<size_t>(size))) {
            Log::error("requestFrame: failed to read %lld bytes of pixel data", size);
            abortConnection();
            return FrameStatus::ERROR;
        }
        return FrameStatus::RECEIVED;
    }
};
