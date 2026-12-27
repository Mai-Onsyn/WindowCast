module;
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <json.hpp>
export module display.WindowApplication;
import client.SocketClient;
import display.FrameBufferWindow;
import display.RemoteRenderer;
import buffer.FrameBuffer;
import util.Thread;
import util.Time;

// GLFW key -> Windows virtual-key code（仅覆盖常用按键，未知返回 0）
static int glfwKeyToVk(const int key) {
    if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z) return key;              // VK_A..VK_Z 同值
    if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9) return key;              // VK_0..VK_9 同值
    if (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F24) return 0x70 + (key - GLFW_KEY_F1);
    if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9) return 0x60 + (key - GLFW_KEY_KP_0);

    switch (key) {
        case GLFW_KEY_SPACE: return 0x20;
        case GLFW_KEY_APOSTROPHE: return 0xDE;       // VK_OEM_7 ' "
        case GLFW_KEY_COMMA: return 0xBC;            // VK_OEM_COMMA
        case GLFW_KEY_MINUS: return 0xBD;            // VK_OEM_MINUS
        case GLFW_KEY_PERIOD: return 0xBE;           // VK_OEM_PERIOD
        case GLFW_KEY_SLASH: return 0xBF;            // VK_OEM_2
        case GLFW_KEY_SEMICOLON: return 0xBA;        // VK_OEM_1
        case GLFW_KEY_EQUAL: return 0xBB;            // VK_OEM_PLUS
        case GLFW_KEY_LEFT_BRACKET: return 0xDB;     // VK_OEM_4
        case GLFW_KEY_BACKSLASH: return 0xDC;        // VK_OEM_5
        case GLFW_KEY_RIGHT_BRACKET: return 0xDD;    // VK_OEM_6
        case GLFW_KEY_GRAVE_ACCENT: return 0xC0;     // VK_OEM_3
        case GLFW_KEY_ESCAPE: return 0x1B;
        case GLFW_KEY_ENTER: return 0x0D;
        case GLFW_KEY_TAB: return 0x09;
        case GLFW_KEY_BACKSPACE: return 0x08;
        case GLFW_KEY_INSERT: return 0x2D;
        case GLFW_KEY_DELETE: return 0x2E;
        case GLFW_KEY_RIGHT: return 0x27;
        case GLFW_KEY_LEFT: return 0x25;
        case GLFW_KEY_DOWN: return 0x28;
        case GLFW_KEY_UP: return 0x26;
        case GLFW_KEY_PAGE_UP: return 0x21;
        case GLFW_KEY_PAGE_DOWN: return 0x22;
        case GLFW_KEY_HOME: return 0x24;
        case GLFW_KEY_END: return 0x23;
        case GLFW_KEY_CAPS_LOCK: return 0x14;
        case GLFW_KEY_SCROLL_LOCK: return 0x91;
        case GLFW_KEY_NUM_LOCK: return 0x90;
        case GLFW_KEY_PRINT_SCREEN: return 0x2C;
        case GLFW_KEY_PAUSE: return 0x13;
        case GLFW_KEY_KP_DECIMAL: return 0x6E;
        case GLFW_KEY_KP_DIVIDE: return 0x6F;
        case GLFW_KEY_KP_MULTIPLY: return 0x6A;
        case GLFW_KEY_KP_SUBTRACT: return 0x6D;
        case GLFW_KEY_KP_ADD: return 0x6B;
        case GLFW_KEY_KP_ENTER: return 0x0D;
        case GLFW_KEY_KP_EQUAL: return 0xBB;
        case GLFW_KEY_LEFT_SHIFT: return 0xA0;
        case GLFW_KEY_LEFT_CONTROL: return 0xA2;
        case GLFW_KEY_LEFT_ALT: return 0xA4;
        case GLFW_KEY_LEFT_SUPER: return 0x5B;
        case GLFW_KEY_RIGHT_SHIFT: return 0xA1;
        case GLFW_KEY_RIGHT_CONTROL: return 0xA3;
        case GLFW_KEY_RIGHT_ALT: return 0xA5;
        case GLFW_KEY_RIGHT_SUPER: return 0x5C;
        case GLFW_KEY_MENU: return 0x5D;
        default: return 0;
    }
}

export class WindowApplication {
    static constexpr int TARGET_FRAMERATE = 60;

    std::shared_ptr<SocketClient> client;
    int64_t hwnd = 0;

    std::unique_ptr<FramebufferWindow> window;
    std::unique_ptr<RemoteRenderer> renderer;
    std::unique_ptr<Thread> worker;

    std::atomic<bool> closeRequested{false};
    std::atomic<bool> open{false};

    std::mutex initMutex;
    std::condition_variable initCv;
    bool initDone = false;
    bool initSucceeded = false;

    // 窗口线程内使用的状态（仅窗口线程 / 渲染线程初始化阶段访问）
    int lastFrameWidth = 0;
    int lastFrameHeight = 0;
    double cursorX = 0.0;
    double cursorY = 0.0;
    std::set<int> pressedKeys;
    bool mouseDown[3] = {false, false, false};

    void finishInit(const bool ok) {
        {
            std::lock_guard lock(initMutex);
            initDone = true;
            initSucceeded = ok;
        }
        initCv.notify_all();
    }

    void sendControlJson(const nlohmann::json& payload) const {
        if (!client) return;
        client->sendControl(payload.dump());
    }

    // 显示窗口内容坐标 -> 当前帧图像像素坐标（捕获帧为整窗，含标题栏/边框）
    void mapCursorToFrame(const double cx, const double cy, int& outX, int& outY) const {
        int cw = 0, ch = 0;
        window->contentSize(cw, ch);
        const int fw = lastFrameWidth > 0 ? lastFrameWidth : cw;
        const int fh = lastFrameHeight > 0 ? lastFrameHeight : ch;
        if (cw <= 0 || ch <= 0 || fw <= 0 || fh <= 0) {
            outX = 0;
            outY = 0;
            return;
        }
        const double rx = cx * static_cast<double>(fw) / static_cast<double>(cw);
        const double ry = cy * static_cast<double>(fh) / static_cast<double>(ch);
        outX = static_cast<int>(std::lround(std::clamp(rx, 0.0, static_cast<double>(fw - 1))));
        outY = static_cast<int>(std::lround(std::clamp(ry, 0.0, static_cast<double>(fh - 1))));
    }

    void sendCursorPosition() {
        int x = 0, y = 0;
        mapCursorToFrame(cursorX, cursorY, x, y);
        sendControlJson({
            {"op", "mouseMove"},
            {"hwnd", static_cast<uint64_t>(hwnd)},
            {"x", x},
            {"y", y}
        });
    }

    void onKey(const int key, const int scancode, const int action, const int /*mods*/) {
        if (key == GLFW_KEY_UNKNOWN) return;
        const bool down = action != GLFW_RELEASE;
        if (down) pressedKeys.insert(key);
        else pressedKeys.erase(key);

        const int vk = glfwKeyToVk(key);
        if (vk == 0) return;

        sendControlJson({
            {"op", "key"},
            {"hwnd", static_cast<uint64_t>(hwnd)},
            {"vk", static_cast<uint32_t>(vk)},
            {"scancode", static_cast<uint32_t>(scancode)},
            {"down", down}
        });
    }

    void onCursorPos(const double x, const double y) {
        cursorX = x;
        cursorY = y;
        if (!window->isFocused()) return;
        sendCursorPosition();
    }

    void onMouseButton(const int button, const int action, const int /*mods*/) {
        if (button < 0 || button > 2) return;
        window->cursorPos(cursorX, cursorY);
        const bool down = action != GLFW_RELEASE;
        mouseDown[button] = down;

        int x = 0, y = 0;
        mapCursorToFrame(cursorX, cursorY, x, y);
        sendControlJson({
            {"op", "mouseButton"},
            {"hwnd", static_cast<uint64_t>(hwnd)},
            {"button", button},
            {"down", down},
            {"x", x},
            {"y", y}
        });
    }

    void onScroll(const double /*xoffset*/, const double yoffset) {
        if (!window->isFocused()) return;
        window->cursorPos(cursorX, cursorY);
        const int delta = static_cast<int>(std::lround(yoffset * 120.0));
        if (delta == 0) return;

        int x = 0, y = 0;
        mapCursorToFrame(cursorX, cursorY, x, y);
        sendControlJson({
            {"op", "mouseWheel"},
            {"hwnd", static_cast<uint64_t>(hwnd)},
            {"delta", delta},
            {"x", x},
            {"y", y}
        });
    }

    void onWindowResize(const int width, const int height) {
        if (width <= 0 || height <= 0) return;
        sendControlJson({
            {"op", "resize"},
            {"hwnd", static_cast<uint64_t>(hwnd)},
            {"width", width},
            {"height", height}
        });
    }

    // 窗口失焦时补发所有按下的键鼠抬起，避免远端卡键
    void releaseAllInput() {
        for (const int key : pressedKeys) {
            const int vk = glfwKeyToVk(key);
            if (vk == 0) continue;
            const int scancode = glfwGetKeyScancode(key);
            if (scancode < 0) continue;
            sendControlJson({
                {"op", "key"},
                {"hwnd", static_cast<uint64_t>(hwnd)},
                {"vk", static_cast<uint32_t>(vk)},
                {"scancode", static_cast<uint32_t>(scancode)},
                {"down", false}
            });
        }
        pressedKeys.clear();

        int x = 0, y = 0;
        mapCursorToFrame(cursorX, cursorY, x, y);
        for (int button = 0; button < 3; ++button) {
            if (!mouseDown[button]) continue;
            mouseDown[button] = false;
            sendControlJson({
                {"op", "mouseButton"},
                {"hwnd", static_cast<uint64_t>(hwnd)},
                {"button", button},
                {"down", false},
                {"x", x},
                {"y", y}
            });
        }
    }

    void onFocus(const int focused) {
        if (!focused) releaseAllInput();
    }

    void wireCallbacks() {
        window->setKeyCallback([this](const int key, const int scancode, const int action, const int mods) {
            onKey(key, scancode, action, mods);
        });
        window->setMousePosCallback([this](const double x, const double y) {
            onCursorPos(x, y);
        });
        window->setMouseButtonCallback([this](const int button, const int action, const int mods) {
            onMouseButton(button, action, mods);
        });
        window->setScrollCallback([this](const double xoffset, const double yoffset) {
            onScroll(xoffset, yoffset);
        });
        window->setFocusCallback([this](const int focused) {
            onFocus(focused);
        });
        window->setWindowSizeCallback([this](const int width, const int height) {
            onWindowResize(width, height);
        });
    }

    void run(const StopToken& st) {
        if (!window->initialize()) {
            finishInit(false);
            return;
        }
        open.store(true, std::memory_order_release);

        // 连接建立后把被控窗口放到 (0,0)，尺寸对齐控制端窗口内容尺寸
        int contentWidth = 0, contentHeight = 0;
        window->contentSize(contentWidth, contentHeight);
        if (contentWidth > 0 && contentHeight > 0) {
            sendControlJson({
                {"op", "setRect"},
                {"hwnd", static_cast<uint64_t>(hwnd)},
                {"x", 0},
                {"y", 0},
                {"width", contentWidth},
                {"height", contentHeight}
            });
        }

        finishInit(true);

        renderer->start();

        constexpr int64_t frameIntervalMs = 1000 / TARGET_FRAMERATE;
        int64_t frameStart = millisTime();

        while (!st.stop_requested() && !closeRequested.load(std::memory_order_acquire) && !window->shouldClose() &&
               !renderer->isRemoteClosed()) {
            bool isNew = false;
            FrameBuffer* fb = renderer->getDisplayBuffer(&isNew);
            if (isNew && fb != nullptr && fb->width > 0 && fb->height > 0) {
                // 窗口尺寸由控制端决定，这里只记录远端帧尺寸用于坐标映射
                lastFrameWidth = fb->width;
                lastFrameHeight = fb->height;
                window->update(fb);
            } else {
                window->update();
            }
            renderer->releaseDisplayBuffer();

            const int64_t elapsed = millisTime() - frameStart;
            if (elapsed < frameIntervalMs) {
                Thread::sleep(static_cast<uint64_t>(frameIntervalMs - elapsed));
            }
            frameStart = millisTime();
        }

        releaseAllInput();
        renderer->stop();
        window->close();
        open.store(false, std::memory_order_release);
    }

public:
    WindowApplication(std::shared_ptr<SocketClient> socketClient, const int64_t hwnd, std::string title,
                      const int width, const int height, const int targetFps = 60)
        : client(std::move(socketClient)), hwnd(hwnd),
          window(std::make_unique<FramebufferWindow>(width, height, std::move(title))),
          renderer(std::make_unique<RemoteRenderer>(client, hwnd, targetFps)) {
        wireCallbacks();
    }

    ~WindowApplication() {
        close();
    }

    WindowApplication(const WindowApplication&) = delete;
    WindowApplication& operator=(const WindowApplication&) = delete;

    // 启动窗口线程并等待窗口初始化结果
    bool start() {
        if (worker) return true;
        worker.reset(new BasicThread([this](const StopToken& st) { run(st); }));
        worker->start();

        std::unique_lock lock(initMutex);
        initCv.wait(lock, [this] { return initDone; });
        return initSucceeded;
    }

    // 任意线程可调用；窗口线程在下一轮检查到标志后退出
    void requestClose() {
        closeRequested.store(true, std::memory_order_release);
    }

    // 等待窗口线程退出（会阻塞直到 fetch 线程 join 完成）
    void close() {
        requestClose();
        if (worker) {
            worker->interrupt();
            worker->join();
            worker.reset();
        }
    }

    [[nodiscard]] bool isOpen() const {
        return open.load(std::memory_order_acquire);
    }
};
