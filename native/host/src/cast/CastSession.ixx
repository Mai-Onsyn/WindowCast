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
    uint64_t currentHwnd = 0;

public:
    ~CastSession() {
        stopAll();
    }

    bool start(const uint64_t hwndValue) {
        if (hwndValue == 0) return false;
        const HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(hwndValue));
        if (!IsWindow(hwnd) || IsIconic(hwnd)) return false;
        if (captures.contains(hwndValue)) return false;

        auto capture = std::make_unique<WGCScreenCapture>();
        if (!capture->initialize() || !capture->startWindowCapture(hwnd)) {
            Log::error("Failed to start window capture: %d", hwndValue);
            return false;
        }

        captures[hwndValue] = std::move(capture);
        currentHwnd = hwndValue;
        Log::info("Window capture started: %d", hwndValue);
        return true;
    }

    bool stop(const uint64_t hwndValue) {
        const auto it = captures.find(hwndValue);
        if (it == captures.end()) return false;
        captures.erase(it);
        if (currentHwnd == hwndValue) {
            currentHwnd = captures.empty() ? 0 : captures.begin()->first;
        }
        return true;
    }

    void stopAll() {
        captures.clear();
        currentHwnd = 0;
    }

    // 协议里的 REQUEST_FRAME/STOP_WINDOW_CAST 暂时没有 hwnd 参数，默认操作最近启动的捕获
    FrameResult grabFrame(const FrameBuffer*& out) {
        out = nullptr;
        if (currentHwnd == 0) return FrameResult::NOT_CASTING;

        const auto it = captures.find(currentHwnd);
        if (it == captures.end()) return FrameResult::NOT_CASTING;

        CaptureResult result = CaptureResult::INVALID_STATUS;
        out = it->second->getFrame(result);
        switch (result) {
            case CaptureResult::SUCCESS:
                return out ? FrameResult::FRAME : FrameResult::INVALID;
            case CaptureResult::OLD_FRAME:
                return FrameResult::OLD_FRAME;
            case CaptureResult::CLOSED: {
                captures.erase(it);
                currentHwnd = captures.empty() ? 0 : captures.begin()->first;
                return FrameResult::CLOSED;
            }
            default:
                return FrameResult::INVALID;
        }
    }

    void releaseFrame() {
        const auto it = captures.find(currentHwnd);
        if (it != captures.end()) {
            it->second->releaseFrame();
        }
    }
};
