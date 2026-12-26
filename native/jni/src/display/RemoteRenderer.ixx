module;
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
export module display.RemoteRenderer;
import client.SocketClient;
import buffer.TripleBuffer;
import buffer.FrameBuffer;
import util.Thread;
import util.Logger;

/**
 * 通过共享的 SocketClient 持续拉取指定窗口的画面，写入 TripleBuffer。
 * 窗口线程通过 getDisplayBuffer/releaseDisplayBuffer 取最新帧显示。
 */
export class RemoteRenderer {
    std::shared_ptr<SocketClient> client;
    int64_t hwnd = 0;
    int targetFps = 60;
    TripleBuffer buffer{1, 1};
    std::unique_ptr<Thread> worker;
    std::atomic<bool> stopFlag{false};
    bool firstFrameLogged = false;

    void run(const StopToken& st) {
        const int fps = targetFps > 0 ? targetFps : 60;
        const uint64_t intervalMs = static_cast<uint64_t>(std::max(1, 1000 / fps));

        while (!st.stop_requested() && !stopFlag.load(std::memory_order_acquire)) {
            FrameBuffer* fb = buffer.getRenderBuffer();
            if (client && client->requestFrame(hwnd, *fb)) {
                buffer.commit();
                if (!firstFrameLogged) {
                    firstFrameLogged = true;
                    Log::info("RemoteRenderer: first frame received (%dx%d) for hwnd=%lld",
                              fb->width, fb->height, static_cast<long long>(hwnd));
                }
            }
            // 空帧或出错：requestFrame 不会动已提交的显示内容，继续下一轮即可
            Thread::sleep(intervalMs);
        }
    }

public:
    RemoteRenderer(std::shared_ptr<SocketClient> client, const int64_t hwnd, const int targetFps = 60)
        : client(std::move(client)), hwnd(hwnd), targetFps(targetFps) {}

    ~RemoteRenderer() {
        stop();
    }

    RemoteRenderer(const RemoteRenderer&) = delete;
    RemoteRenderer& operator=(const RemoteRenderer&) = delete;

    void start() {
        if (worker) return;
        stopFlag.store(false, std::memory_order_release);
        worker.reset(new BasicThread([this](const StopToken& st) { run(st); }));
        worker->start();
    }

    void stop() {
        stopFlag.store(true, std::memory_order_release);
        if (worker) {
            worker->interrupt();
            worker->join();
            worker.reset();
        }
    }

    [[nodiscard]] FrameBuffer* getDisplayBuffer(bool* isNew = nullptr) {
        return buffer.getDisplayBuffer(isNew);
    }

    void releaseDisplayBuffer() {
        buffer.releaseDisplayBuffer();
    }
};
