module;
#include <cstdint>
export module stream.OutputStream;

export class OutputStream {
public:
    virtual ~OutputStream() = default;

    // return: 0 成功 -1 失败
    virtual int write(uint8_t data) = 0;

    virtual int64_t write(const uint8_t* data, const size_t len) {
        for (size_t i = 0; i < len; ++i) {
            if (write(data[i]) != 0) return -1;
        }
        return static_cast<int64_t>(len);
    }

    virtual void close() = 0;
};
