module;
#include <bit>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>
#include <mutex>
#include <new>
#include <string>
#include <json.hpp>
export module client.SocketClient;
import net.socket.SocketConnection;
import stream.SocketStream;
import stream.DataInputStream;
import stream.OutputStream;
import buffer.FrameBuffer;
import net.Package;
import net.Command;
import util.Logger;

using std::string;

export class SocketClient {
    SocketConnection conn;
    std::mutex mtx;
    bool running = false;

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
        running = false;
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
        if (running) return true;
        if (!conn.connect()) return false;
        running = true;
        return true;
    }

    bool stop() {
        std::lock_guard lock(mtx);
        if (!running) return true;

        DataInputStream closePkg = PackageEncoder::encodePackage(Command::CLOSE, nullptr, 0);
        const bool sent = sendPackage(closePkg);
        conn.close();
        running = false;
        return sent;
    }

    bool isRunning() {
        std::lock_guard lock(mtx);
        return running;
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

    bool requestFrame(const int64_t hwnd, FrameBuffer& fb) {
        std::lock_guard lock(mtx);
        if (!running) return false;

        uint8_t payload[8];
        encodeHwnd(hwnd, payload);
        DataInputStream req = PackageEncoder::encodePackage(Command::REQUEST_FRAME, payload, sizeof(payload));
        if (!sendPackage(req)) {
            Log::error("Failed to send package: %d", static_cast<int>(Command::REQUEST_FRAME));
            abortConnection();
            return false;
        }

        Package pkg = PackageDecoder::decodePackage(conn.inputStream());
        if (!pkg.dataInput) {
            Log::error("requestFrame: failed to decode response package");
            abortConnection();
            return false;
        }
        if (pkg.cmd != Command::REQUEST_FRAME || pkg.pkgLen < 4) {
            Log::error("requestFrame: unexpected response cmd=%d pkgLen=%d",
                       static_cast<int>(pkg.cmd), pkg.pkgLen);
            abortConnection();
            return false;
        }
        DataInputStream& in = *pkg.dataInput;

        // 响应体：[4字节大端json长度][json][帧像素]
        uint8_t lenBytes[4];
        if (!in.readExact(lenBytes, sizeof(lenBytes))) {
            Log::error("requestFrame: failed to read json length");
            abortConnection();
            return false;
        }
        const uint32_t jsonLen = decodeU32BE(lenBytes);
        if (static_cast<int64_t>(jsonLen) > pkg.pkgLen - 4 || jsonLen > 65536u) {
            Log::error("requestFrame: invalid json length %u (pkgLen=%d)", jsonLen, pkg.pkgLen);
            abortConnection();
            return false;
        }

        string jsonStr(jsonLen, '\0');
        if (jsonLen > 0 && !in.readExact(reinterpret_cast<uint8_t*>(jsonStr.data()), jsonLen)) {
            Log::error("requestFrame: failed to read json header");
            abortConnection();
            return false;
        }

        int64_t width = 0;
        int64_t height = 0;
        int64_t size = 0;
        bool parsed = false;
        try {
            const nlohmann::json header = nlohmann::json::parse(jsonStr);
            if (header.is_object()) {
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
            return false;
        }

        const int64_t remaining = static_cast<int64_t>(pkg.pkgLen) - 4 - static_cast<int64_t>(jsonLen);
        if (size != remaining) {
            Log::error("requestFrame: size mismatch, header size=%lld remaining=%lld",
                       size, remaining);
            abortConnection();
            return false;
        }

        if (size == 0) {
            // 空帧：{width:0, height:0, size:0}，无像素数据
            if (width != 0 || height != 0) {
                Log::error("requestFrame: empty frame with non-zero dims %dx%d", width, height);
                abortConnection();
            }
            return false;
        }

        constexpr int64_t intMax = std::numeric_limits<int>::max();
        if (width == 0 || height == 0 || width > intMax || height > intMax) {
            Log::error("requestFrame: invalid frame dims %lldx%lld", width, height);
            abortConnection();
            return false;
        }
        const int64_t pixels = width * height;
        if (pixels > intMax / 4 || pixels * 4 != size) {
            Log::error("requestFrame: pixel data mismatch %lldx%lld size=%lld", width, height, size);
            abortConnection();
            return false;
        }

        try {
            if (fb.width != static_cast<int>(width) || fb.height != static_cast<int>(height)) {
                fb.resize(static_cast<int>(width), static_cast<int>(height));
            }
        } catch (const std::bad_alloc&) {
            Log::error("requestFrame: failed to allocate frame buffer %lldx%lld", width, height);
            abortConnection();
            return false;
        }

        if (!in.readExact(fb.getBuffer(), static_cast<size_t>(size))) {
            Log::error("requestFrame: failed to read %lld bytes of pixel data", size);
            abortConnection();
            return false;
        }
        return true;
    }
};
