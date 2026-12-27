module;
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include "json.hpp"
export module server.CommandHandler;
import net.Command;
import net.Package;
import stream.InputStream;
import stream.OutputStream;
import stream.DataInputStream;
import util.Logger;
import win.WindowQuery;
import cast.CastSession;
import server.ControlDispatcher;
import codec.JpegCodec;

// 把 [4字节大端json长度][json][帧像素] 拼成一个顺序流，帧数据不复制
class FramePayloadInputStream final : public InputStream {
    std::string prefix;
    const uint8_t* frame;
    size_t frameSize;
    size_t pos = 0;
    size_t total;

public:
    FramePayloadInputStream(std::string prefixData, const uint8_t* frameData, const size_t frameBytes)
        : prefix(std::move(prefixData)), frame(frameData), frameSize(frameBytes),
          total(prefix.size() + frameBytes) {}

    int read() override {
        if (pos >= total) return -1;
        const size_t p = pos++;
        return p < prefix.size()
                   ? static_cast<uint8_t>(prefix[p])
                   : frame[p - prefix.size()];
    }

    int64_t read(uint8_t* buffer, const size_t count) override {
        if (count == 0) return 0;
        if (pos >= total) return -1;

        const size_t want = std::min(count, total - pos);
        size_t written = 0;

        if (pos < prefix.size()) {
            const size_t n = std::min(want, prefix.size() - pos);
            std::memcpy(buffer, prefix.data() + pos, n);
            pos += n;
            written += n;
        }
        if (written < want) {
            const size_t n = want - written;
            std::memcpy(buffer + written, frame + (pos - prefix.size()), n);
            pos += n;
            written += n;
        }
        return static_cast<int64_t>(written);
    }

    int64_t available() override {
        return static_cast<int64_t>(total - pos);
    }

    void close() override {
        pos = total;
    }
};

uint64_t decodeU64BE(const uint8_t* bytes) {
    uint64_t value = 0;
    for (int i = 0; i < 8; ++i) {
        value = (value << 8) | bytes[i];
    }
    return value;
}

nlohmann::json windowToJson(const WindowInfo& info) {
    return {
        {"hwnd", info.hwnd},
        {"title", info.title},
        {"className", info.className},
        {"processId", info.processId},
        {"processName", info.processName},
        {"x", info.x},
        {"y", info.y},
        {"width", info.width},
        {"height", info.height},
        {"minimized", info.minimized}
    };
}

export class CommandHandler {
    OutputStream* os;
    CastSession castSession;
    ControlDispatcher controlDispatcher;
    JpegEncoder jpegEncoder;

    static void drain(DataInputStream& in) {
        uint8_t tmp[64];
        while (in.available() > 0) {
            const int64_t n = in.read(tmp, static_cast<size_t>(std::min<int64_t>(in.available(), sizeof(tmp))));
            if (n <= 0) break;
        }
    }

    static bool readHwnd(DataInputStream& in, uint64_t& hwnd) {
        uint8_t bytes[8]{};
        if (!in.readExact(bytes, sizeof(bytes))) return false;
        hwnd = decodeU64BE(bytes);
        return true;
    }

    bool sendStream(DataInputStream& pkg) {
        uint8_t buffer[4096];
        while (pkg.available() > 0) {
            const int64_t n = pkg.read(buffer, sizeof(buffer));
            if (n <= 0) return false;
            if (os->write(buffer, static_cast<size_t>(n)) != n) return false;
        }
        return true;
    }

    bool sendJson(const Command cmd, const nlohmann::json& json) {
        std::string body = json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        DataInputStream pkg = PackageEncoder::encodePackage(
            cmd, reinterpret_cast<uint8_t*>(body.data()), body.size());
        return sendStream(pkg);
    }

    bool sendResult(const Command cmd, const uint8_t result) {
        uint8_t data = result;
        DataInputStream pkg = PackageEncoder::encodePackage(cmd, &data, 1);
        return sendStream(pkg);
    }

    bool sendEmptyFrame() {
        // 空帧也遵循 [4字节大端json长度][json] 的帧响应格式，
        // 与带像素数据的帧保持同一解析路径（否则客户端会把 json 开头当成长度字段）
        const std::string json = nlohmann::json{
            {"width", 0},
            {"height", 0},
            {"size", 0}
        }.dump();
        const uint32_t jsonLen = static_cast<uint32_t>(json.size());
        std::string body(4, '\0');
        body[0] = static_cast<char>((jsonLen >> 24) & 0xFF);
        body[1] = static_cast<char>((jsonLen >> 16) & 0xFF);
        body[2] = static_cast<char>((jsonLen >> 8) & 0xFF);
        body[3] = static_cast<char>(jsonLen & 0xFF);
        body += json;
        DataInputStream pkg = PackageEncoder::encodePackage(
            REQUEST_FRAME, reinterpret_cast<uint8_t*>(body.data()), body.size());
        return sendStream(pkg);
    }

    bool sendClosedFrame() {
        // 目标窗口已关闭/共享已停止：通知控制端自动关闭显示窗口
        const std::string json = nlohmann::json{
            {"closed", true},
            {"width", 0},
            {"height", 0},
            {"size", 0}
        }.dump();
        const uint32_t jsonLen = static_cast<uint32_t>(json.size());
        std::string body(4, '\0');
        body[0] = static_cast<char>((jsonLen >> 24) & 0xFF);
        body[1] = static_cast<char>((jsonLen >> 16) & 0xFF);
        body[2] = static_cast<char>((jsonLen >> 8) & 0xFF);
        body[3] = static_cast<char>(jsonLen & 0xFF);
        body += json;
        DataInputStream pkg = PackageEncoder::encodePackage(
            REQUEST_FRAME, reinterpret_cast<uint8_t*>(body.data()), body.size());
        return sendStream(pkg);
    }

    bool handleWindowList(DataInputStream& in) {
        if (in.available() != 0) {
            drain(in);
            return sendJson(REQUEST_HWND_LIST, nlohmann::json::array());
        }

        nlohmann::json windows = nlohmann::json::array();
        for (const auto& info : WindowQuery::listWindows()) {
            windows.push_back(windowToJson(info));
        }
        return sendJson(REQUEST_HWND_LIST, windows);
    }

    bool handleQueryActive(DataInputStream& in) {
        if (in.available() != 8) {
            drain(in);
            return sendJson(QUERY_ACTIVE, {{"exists", false}, {"capturable", false}});
        }

        uint64_t hwnd = 0;
        if (!readHwnd(in, hwnd)) return false;

        const bool exists = WindowQuery::exists(hwnd);
        const bool capturable = exists && WindowQuery::capturable(hwnd);
        return sendJson(QUERY_ACTIVE, {{"exists", exists}, {"capturable", capturable}});
    }

    bool handleQueryHwnd(DataInputStream& in) {
        if (in.available() != 8) {
            drain(in);
            return sendJson(QUERY_HWND, nlohmann::json());
        }

        uint64_t hwnd = 0;
        if (!readHwnd(in, hwnd)) return false;

        WindowInfo info;
        if (!WindowQuery::query(hwnd, info)) {
            return sendJson(QUERY_HWND, nlohmann::json());
        }
        return sendJson(QUERY_HWND, windowToJson(info));
    }

    bool handleStartWindowCast(DataInputStream& in) {
        if (in.available() != 8) {
            drain(in);
            return sendResult(START_WINDOW_CAST, 1);
        }

        uint64_t hwnd = 0;
        if (!readHwnd(in, hwnd)) return false;

        return sendResult(START_WINDOW_CAST, castSession.start(hwnd) ? 0 : 1);
    }

    bool handleRequestFrame(DataInputStream& in) {
        if (in.available() != 8) {
            drain(in);
            return sendEmptyFrame();
        }

        uint64_t hwnd = 0;
        if (!readHwnd(in, hwnd)) return false;

        const FrameBuffer* frame = nullptr;
        const FrameResult result = castSession.grabFrame(hwnd, frame);
        if (result == FrameResult::CLOSED || result == FrameResult::NOT_CASTING) {
            controlDispatcher.remove(hwnd);
            return sendClosedFrame();
        }
        if (result != FrameResult::FRAME || !frame) {
            return sendEmptyFrame();
        }

        const int width = frame->width;
        const int height = frame->height;

        // 同步编码为 JPEG 后立即归还帧缓冲，避免长时间占用采集端缓冲
        const bool encoded = jpegEncoder.isValid() &&
                             jpegEncoder.encode(frame->getBuffer(), width, height);
        castSession.releaseFrame(hwnd);
        if (!encoded) {
            Log::error("JPEG encode failed: %s",
                       jpegEncoder.isValid() ? jpegEncoder.lastError() : "encoder not initialized");
            return sendEmptyFrame();
        }

        const int64_t payloadBytes = static_cast<int64_t>(jpegEncoder.size());
        const nlohmann::json header = {
            {"width", width},
            {"height", height},
            {"size", payloadBytes},
            {"format", "jpeg"}
        };
        std::string json = header.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);

        const int64_t maxPayload = std::numeric_limits<int32_t>::max();
        const int64_t jsonSize = static_cast<int64_t>(json.size());
        if (payloadBytes <= 0 || jsonSize > maxPayload - 4 || payloadBytes > maxPayload - 4 - jsonSize) {
            return sendEmptyFrame();
        }

        // 前4字节：json长度（大端）
        const uint32_t jsonLen = static_cast<uint32_t>(jsonSize);
        std::string prefix(4, '\0');
        prefix[0] = static_cast<uint8_t>((jsonLen >> 24) & 0xFF);
        prefix[1] = static_cast<uint8_t>((jsonLen >> 16) & 0xFF);
        prefix[2] = static_cast<uint8_t>((jsonLen >> 8) & 0xFF);
        prefix[3] = static_cast<uint8_t>(jsonLen & 0xFF);
        prefix += json;

        FramePayloadInputStream payload(
            prefix, jpegEncoder.data(), static_cast<size_t>(payloadBytes));
        DataInputStream pkg = PackageEncoder::encodePackage(
            REQUEST_FRAME, payload, 4 + jsonSize + payloadBytes);
        return sendStream(pkg);
    }

    bool handleControl(DataInputStream& in) {
        // 控制指令无回执（fire-and-forget），解析/注入失败只打日志，不关闭连接
        const int64_t len = in.available();
        if (len <= 0 || len > 4096) {
            drain(in);
            Log::warn("CONTROL: invalid body length %d", static_cast<int>(len));
            return true;
        }
        std::string body(static_cast<size_t>(len), '\0');
        if (!in.readExact(reinterpret_cast<uint8_t*>(body.data()), body.size())) {
            Log::error("CONTROL: failed to read body");
            return false;
        }
        controlDispatcher.handle(body);
        return true;
    }

    bool handleStopWindowCast(DataInputStream& in) {
        if (in.available() != 8) {
            drain(in);
            return sendResult(STOP_WINDOW_CAST, 1);
        }

        uint64_t hwnd = 0;
        if (!readHwnd(in, hwnd)) return false;

        const bool stopped = castSession.stop(hwnd);
        controlDispatcher.remove(hwnd);
        // 目标窗口已被关闭时停止共享视为幂等成功
        const bool gone = !WindowQuery::exists(hwnd);
        return sendResult(STOP_WINDOW_CAST, (stopped || gone) ? 0 : 1);
    }

public:
    explicit CommandHandler(OutputStream* s) : os(s) {}

    bool handleCommand(const Command cmd, DataInputStream* dataStream) {
        if (!dataStream) return false;

        switch (cmd) {
            case REQUEST_HWND_LIST:
                return handleWindowList(*dataStream);
            case QUERY_HWND:
                return handleQueryHwnd(*dataStream);
            case QUERY_ACTIVE:
                return handleQueryActive(*dataStream);
            case START_WINDOW_CAST:
                return handleStartWindowCast(*dataStream);
            case REQUEST_FRAME:
                return handleRequestFrame(*dataStream);
            case STOP_WINDOW_CAST:
                return handleStopWindowCast(*dataStream);
            case CONTROL:
                return handleControl(*dataStream);
            default:
                Log::error("Unsupported command: %d", static_cast<int>(cmd));
                return false;
        }
    }
};
