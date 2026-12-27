module;
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <memory>
#include <unordered_map>
export module cast.CastSession;
import win.ScreenCapture;
import win.WGCScreenCapture;
import buffer.FrameBuffer;
import util.Logger;

export enum class FrameResult {
    FRAME,
    OLD_FRAME,
    NOT_CASTING,
    CLOSED,
    INVALID
};

export class CastSession {
    std::unordered_map<uint64_t, std::unique_ptr<ScreenCapture>> captures;

public:
    ~CastSession() {
        stopAll();
    }

    bool start(const uint64_t hwndValue) {
        if (hwndValue == 0) return false;
        const HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(hwndValue));
        if (!IsWindow(hwnd) || IsIconic(hwnd)) {
            Log::warn("Cannot start window capture: %d (invalid or minimized)", hwndValue);
            return false;
        }

        // 清理目标窗口已销毁的残留捕获，避免旧会话占用资源或干扰后续初始化
        for (auto it = captures.begin(); it != captures.end();) {
            const HWND existing = reinterpret_cast<HWND>(static_cast<uintptr_t>(it->first));
            if (IsWindow(existing)) {
                ++it;
            } else {
                Log::info("Dropping stale window capture: %d", it->first);
                it = captures.erase(it);
            }
        }

        if (captures.contains(hwndValue)) {
            Log::warn("Window capture already running: %d", hwndValue);
            return false;
        }

        auto capture = std::make_unique<WGCScreenCapture>();
        if (!capture->initialize() || !capture->startWindowCapture(hwnd)) {
            Log::error("Failed to start window capture: %d", hwndValue);
            return false;
        }

        captures[hwndValue] = std::move(capture);
        Log::info("Window capture started: %d", hwndValue);
        return true;
    }

    bool stop(const uint64_t hwndValue) {
        return captures.erase(hwndValue) > 0;
    }

    void stopAll() {
        captures.clear();
    }

    FrameResult grabFrame(const uint64_t hwndValue, const FrameBuffer*& out) {
        out = nullptr;

        const auto it = captures.find(hwndValue);
        if (it == captures.end()) return FrameResult::NOT_CASTING;

        // 目标窗口已销毁：立即清理并上报关闭，不依赖 WGC 的 Closed 事件
        const HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(hwndValue));
        if (!IsWindow(hwnd)) {
            Log::info("Target window gone, closing capture: %d", hwndValue);
            captures.erase(it);
            return FrameResult::CLOSED;
        }

        CaptureResult result = CaptureResult::INVALID_STATUS;
        out = it->second->getFrame(result);
        switch (result) {
            case CaptureResult::SUCCESS:
                return out ? FrameResult::FRAME : FrameResult::INVALID;
            case CaptureResult::OLD_FRAME:
                return FrameResult::OLD_FRAME;
            case CaptureResult::CLOSED: {
                captures.erase(it);
                return FrameResult::CLOSED;
            }
            default:
                return FrameResult::INVALID;
        }
    }

    void releaseFrame(const uint64_t hwndValue) {
        const auto it = captures.find(hwndValue);
        if (it != captures.end()) {
            it->second->releaseFrame();
        }
    }
};
