module;
#include <cstring>
#include <memory>
export module buffer.FrameBuffer;
import util.Logger;

typedef std::unique_ptr<uint8_t[]> UInt8Buffer;

export inline UInt8Buffer makeUInt8Buffer(const size_t size) {
    return std::make_unique_for_overwrite<uint8_t[]>(size);
}

export class FrameBuffer {
    UInt8Buffer colorMap;
public:
    int width, height;

    FrameBuffer() {
        colorMap = nullptr;
        width = 0;
        height = 0;
    }
    FrameBuffer(const int width, const int height): width(width), height(height) {
        colorMap = makeUInt8Buffer(width * height * 4);
    }
    FrameBuffer(FrameBuffer&& other) noexcept = default;
    FrameBuffer& operator=(FrameBuffer&&) noexcept = default;
    FrameBuffer(const FrameBuffer&) = delete;
    FrameBuffer& operator=(const FrameBuffer&) = delete;

    [[nodiscard]] inline uint8_t* getBuffer() const {
        return colorMap.get();
    }

    void resize(const int width, const int height) {
        this->width = width;
        this->height = height;
        colorMap = makeUInt8Buffer(width * height * 4);
    }
};
