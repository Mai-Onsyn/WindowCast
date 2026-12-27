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

export class RemoteRenderer {
    std::shared_ptr<SocketClient> client;
    int64_t hwnd = 0;
    int targetFps = 60;
    TripleBuffer buffer{1, 1};
    std::unique_ptr<Thread> worker;
    std::atomic<bool> stopFlag{false};
    std::atomic<bool> remoteClosed{false};
    bool firstFrameLogged = false;

    void run(const StopToken& st) {
        const int fps = targetFps > 0 ? targetFps : 60;
        const uint64_t intervalMs = static_cast<uint64_t>(std::max(1, 1000 / fps));

        while (!st.stop_requested() && !stopFlag.load(std::memory_order_acquire)) {
            FrameBuffer* fb = buffer.getRenderBuffer();
            const FrameStatus status = client
                                           ? client->requestFrame(hwnd, *fb)
                                           : FrameStatus::ERROR;
            if (status == FrameStatus::RECEIVED) {
                buffer.commit();
                if (!firstFrameLogged) {
                    firstFrameLogged = true;
                    Log::info("RemoteRenderer: first frame received (%dx%d) for hwnd=%lld",
                              fb->width, fb->height, static_cast<long long>(hwnd));
                }
            } else if (status == FrameStatus::CLOSED || status == FrameStatus::ERROR) {
                // 目标窗口已关闭/共享停止，或连接已断开：退出拉流并通知窗口关闭
                Log::info("RemoteRenderer: frame stream ended (status=%d), hwnd=%lld",
                          static_cast<int>(status), static_cast<long long>(hwnd));
                remoteClosed.store(true, std::memory_order_release);
                break;
            }
            // 空帧：requestFrame 不会动已提交的显示内容，继续下一轮即可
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

    [[nodiscard]] bool isRemoteClosed() const {
        return remoteClosed.load(std::memory_order_acquire);
    }

    [[nodiscard]] FrameBuffer* getDisplayBuffer(bool* isNew = nullptr) {
        return buffer.getDisplayBuffer(isNew);
    }

    void releaseDisplayBuffer() {
        buffer.releaseDisplayBuffer();
    }
};
