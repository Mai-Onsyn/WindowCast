module;
#include <algorithm>
#include <cstdint>
export module stream.ByteInputStream;
import stream.InputStream;

export class ByteInputStream : public InputStream {
    uint8_t* data; size_t size, pos = 0;
public:
    ByteInputStream(uint8_t* d, size_t s) : data(d), size(s) {}

    int read() override {
        return pos < size ? data[pos++] : -1;
    }

    int64_t read(uint8_t* buf, const size_t count) override {
        if (pos >= size) return -1;

        const size_t n = std::min(size - pos, count);
        memcpy(buf, data + pos, n);
        pos += n;
        return n;
    }

    int64_t available() override { return size - pos; }

    void close() override { pos = size; }
};