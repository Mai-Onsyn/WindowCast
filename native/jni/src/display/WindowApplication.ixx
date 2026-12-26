module;
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
export module display.WindowApplication;
import client.SocketClient;
import display.FrameBufferWindow;
import display.RemoteRenderer;
import buffer.FrameBuffer;
import util.Thread;
import util.Time;

/**
 * 一个独立的显示窗口（MVP：每个实例独占一个窗口线程）。
 * 线程内完成：初始化窗口 -> 启动 RemoteRenderer 拉帧 -> 展示循环 -> 停止拉帧 -> 清理窗口。
 * 所有 GLFW/OpenGL 调用都只发生在这个线程内。
 */
export class WindowApplication {
    static constexpr int TARGET_FRAMERATE = 60;

    std::unique_ptr<FramebufferWindow> window;
    std::unique_ptr<RemoteRenderer> renderer;
    std::unique_ptr<Thread> worker;

    std::atomic<bool> closeRequested{false};
    std::atomic<bool> open{false};

    std::mutex initMutex;
    std::condition_variable initCv;
    bool initDone = false;
    bool initSucceeded = false;

    void finishInit(const bool ok) {
        {
            std::lock_guard lock(initMutex);
            initDone = true;
            initSucceeded = ok;
        }
        initCv.notify_all();
    }

    void run(const StopToken& st) {
        if (!window->initialize()) {
            finishInit(false);
            return;
        }
        open.store(true, std::memory_order_release);
        finishInit(true);

        renderer->start();

        int lastFrameWidth = 0;
        int lastFrameHeight = 0;
        constexpr int64_t frameIntervalMs = 1000 / TARGET_FRAMERATE;
        int64_t frameStart = millisTime();

        while (!st.stop_requested() && !closeRequested.load(std::memory_order_acquire) && !window->shouldClose()) {
            bool isNew = false;
            FrameBuffer* fb = renderer->getDisplayBuffer(&isNew);
            if (isNew && fb != nullptr && fb->width > 0 && fb->height > 0) {
                // 窗口尺寸跟随源画面尺寸（仅在源尺寸变化时调整）
                if (fb->width != lastFrameWidth || fb->height != lastFrameHeight) {
                    window->resizeTo(fb->width, fb->height);
                    lastFrameWidth = fb->width;
                    lastFrameHeight = fb->height;
                }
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

        renderer->stop();
        window->close();
        open.store(false, std::memory_order_release);
    }

public:
    WindowApplication(std::shared_ptr<SocketClient> socketClient, const int64_t hwnd, std::string title,
                      const int width, const int height, const int targetFps = 60)
        : window(std::make_unique<FramebufferWindow>(width, height, std::move(title))),
          renderer(std::make_unique<RemoteRenderer>(std::move(socketClient), hwnd, targetFps)) {}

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
