module;
#include <cstdint>
export module stream.InputStream;

export class InputStream {
public:
    virtual ~InputStream() = default;

    virtual int read() = 0;

    virtual int64_t read(uint8_t* buffer, const size_t count) {
        int64_t r = 0;
        while (r < count && available() > 0) {
            buffer[r++] = read();
        }
        return r;
    }

    virtual int64_t skip(const size_t count) {
        int64_t s = 0;
        uint8_t b[64];
        while (s < count && available() > 0) {
            int64_t r = read(b, 64);
            if (r > 0) s += r;
        }
        return s;
    }

    virtual void close() = 0;

    virtual int64_t available() = 0;

    bool readExact(uint8_t* dst, const size_t count) {
        size_t off = 0;
        while (off < count) {
            const int64_t n = read(dst + off, count - off);
            if (n <= 0) return false;
            off += static_cast<size_t>(n);
        }
        return true;
    }
};