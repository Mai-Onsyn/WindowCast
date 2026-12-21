module;
#include <memory>
#include <mutex>
#include <stdexcept>
export module buffer.TripleBuffer;
import buffer.FrameBuffer;

typedef std::unique_ptr<FrameBuffer> BufferPtr;
using std::make_unique;

export class TripleBuffer {
    BufferPtr buffers[3];
    int8_t displayBuffer = -1;
    int8_t readyBuffer = -1;
    int8_t renderBuffer = -1;
    bool displayFresh = false;
    std::mutex mtx;

    [[nodiscard]] int8_t findFreeBuffer() const {
        for (int8_t i = 0; i < 3; i++) {
            if (i != displayBuffer && i != readyBuffer) {
                return i;
            }
        }
        return -1;
    }
public:
    TripleBuffer(const int width, const int height) {
        if (width <= 0 || height <= 0) {
            throw std::invalid_argument("Buffer dimensions cannot be zero");
        }

        for (auto& buffer : buffers) {
            buffer = make_unique<FrameBuffer>(width, height);
        }

        displayBuffer = 0;
        readyBuffer = -1;
        renderBuffer = 1;
    }
    ~TripleBuffer() = default;

    TripleBuffer(const TripleBuffer&) = delete;
    TripleBuffer& operator=(const TripleBuffer&) = delete;

    FrameBuffer* getRenderBuffer() {
        std::lock_guard lock(mtx);
        return buffers[renderBuffer].get();
    }

    void commit() {
        std::lock_guard lock(mtx);
        readyBuffer = renderBuffer;
        renderBuffer = findFreeBuffer();
        if (renderBuffer == -1) {
            renderBuffer = displayBuffer;
        }
    }

    /**
     * 获取 display 帧，isNew 表示这一帧自上次获取后是否被更新过
     */
    FrameBuffer* getDisplayBuffer(bool* isNew = nullptr) {
        std::lock_guard lock(mtx);
        bool fresh = false;
        if (readyBuffer != -1) {
            displayBuffer = readyBuffer;
            readyBuffer = -1;
            fresh = true;
        }
        if (displayFresh) {
            fresh = true;
            displayFresh = false;
        }
        if (isNew) {
            *isNew = fresh;
        }
        return buffers[displayBuffer].get();
    }

    void releaseDisplayBuffer() {
        std::lock_guard lock(mtx);
        if (readyBuffer != -1) {
            displayBuffer = readyBuffer;
            readyBuffer = -1;
            displayFresh = true;
        }
    }

    void resize(const int width, const int height) {
        std::lock_guard lock(mtx);
        for (const auto& buffer : buffers) {
            buffer->resize(width, height);
        }
        displayBuffer = 0;
        readyBuffer = -1;
        renderBuffer = 1;
        displayFresh = false;
    }
};
