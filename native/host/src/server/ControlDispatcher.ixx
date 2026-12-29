module;
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include "json.hpp"
export module server.ControlDispatcher;
import win.WindowController;
import util.Logger;

using std::string;

export class ControlDispatcher {
    std::mutex mtx;
    std::unordered_map<uint64_t, std::unique_ptr<WindowController>> controllers;
    std::unordered_set<uint64_t> deadTargets;

    // 调用方需持有 mtx
    WindowController* acquire(const uint64_t hwndValue) {
        if (hwndValue == 0) return nullptr;

        const auto it = controllers.find(hwndValue);
        if (it != controllers.end()) {
            if (it->second && it->second->isValid()) return it->second.get();
            controllers.erase(it);
        }

        const auto hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(hwndValue));
        if (!IsWindow(hwnd)) {
            if (deadTargets.insert(hwndValue).second) {
                Log::warn("Control target window no longer exists: %d", hwndValue);
            }
            return nullptr;
        }
        deadTargets.erase(hwndValue);

        auto controller = std::make_unique<WindowController>(hwnd);
        WindowController* raw = controller.get();
        controllers.emplace(hwndValue, std::move(controller));
        Log::info("Window control attached: %d", hwndValue);
        return raw;
    }

    static bool readButton(const nlohmann::json& j, WindowController::MouseButton& out) {
        switch (j.value("button", -1)) {
            case 0: out = WindowController::MouseButton::Left; return true;
            case 1: out = WindowController::MouseButton::Right; return true;
            case 2: out = WindowController::MouseButton::Middle; return true;
            default: return false;
        }
    }

    void dispatch(const string& body) {
        nlohmann::json j;
        try {
            j = nlohmann::json::parse(body);
        } catch (const std::exception& e) {
            Log::warn("CONTROL: invalid json: %s", e.what());
            return;
        }
        if (!j.is_object()) {
            Log::warn("CONTROL: body is not a json object");
            return;
        }

        const string op = j.value("op", string{});
        const uint64_t hwnd = j.value("hwnd", static_cast<uint64_t>(0));
        if (op.empty() || hwnd == 0) {
            Log::warn("CONTROL: missing op or hwnd");
            return;
        }

        WindowController* controller = acquire(hwnd);
        if (!controller) return;

        try {
            if (op == "setRect") {
                const auto px = j.value("x", 0);
                const auto py = j.value("y", 0);
                const auto w = j.value<uint32_t>("width", 0);
                const auto h = j.value<uint32_t>("height", 0);
                if (!controller->setRect(px, py, w, h)) {
                    Log::warn("CONTROL: setRect failed hwnd=%d %d,%d %dx%d", hwnd, px, py, w, h);
                } else {
                    if (!controller->activate()) {
                        Log::warn("CONTROL: activate failed: %d", hwnd);
                    }
                }
            } else if (op == "move") {
                const auto px = j.value("x", 0);
                const auto py = j.value("y", 0);
                controller->move(px, py);
            } else if (op == "resize") {
                const auto w = j.value<uint32_t>("width", 0);
                const auto h = j.value<uint32_t>("height", 0);
                if (!controller->resize(w, h)) {
                    Log::warn("CONTROL: resize failed hwnd=%d %dx%d", hwnd, w, h);
                }
            } else if (op == "mouseMove") {
                controller->mouseMove(j.value("x", 0), j.value("y", 0));
            } else if (op == "mouseButton") {
                WindowController::MouseButton button;
                if (!readButton(j, button)) {
                    Log::warn("CONTROL: invalid mouse button");
                    return;
                }
                const bool down = j.value("down", false);
                controller->mouseButton(button, down, j.value("x", 0), j.value("y", 0));
            } else if (op == "mouseWheel") {
                controller->mouseWheel(j.value("delta", 0), j.value("x", 0), j.value("y", 0));
            } else if (op == "key") {
                const uint32_t vk = j.value<uint32_t>("vk", 0);
                const uint32_t scancode = j.value<uint32_t>("scancode", 0);
                const bool down = j.value("down", false);
                if (vk == 0) return;
                controller->key(vk, scancode, down);
            } else {
                Log::warn("CONTROL: unknown op: %s", op.c_str());
            }
        } catch (const std::exception& e) {
            Log::warn("CONTROL: dispatch %s failed: %s", op.c_str(), e.what());
        }
    }

public:
    ControlDispatcher() = default;
    ControlDispatcher(const ControlDispatcher&) = delete;
    ControlDispatcher& operator=(const ControlDispatcher&) = delete;

    ~ControlDispatcher() {
        stopAll();
    }

    void handle(const string& body) {
        std::lock_guard lock(mtx);
        dispatch(body);
    }

    void remove(const uint64_t hwndValue) {
        std::lock_guard lock(mtx);
        const auto it = controllers.find(hwndValue);
        if (it != controllers.end()) {
            controllers.erase(it);
            Log::info("Window control detached: %d", hwndValue);
        }
    }

    void stopAll() {
        std::lock_guard lock(mtx);
        controllers.clear();
        deadTargets.clear();
    }
};
