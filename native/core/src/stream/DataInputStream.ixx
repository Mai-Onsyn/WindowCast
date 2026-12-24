module;
#include <cstdint>
#include <algorithm>
#include <memory>
export module stream.DataInputStream;
import stream.InputStream;

export class DataInputStream : public InputStream {
    InputStream* in;
    bool shouldDelete = false;
protected:
    int64_t total;
    int64_t remaining;
public:
    DataInputStream(InputStream& src, const int64_t limit, const bool d = false) : in(&src), shouldDelete(d), total(limit), remaining(limit) {}
    DataInputStream(const DataInputStream&) = delete;

    ~DataInputStream() override { if (shouldDelete) delete in; }

    virtual int64_t totalLength() const { return total; }

    int read() override {
        if (remaining <= 0) return -1;
        const int b = in->read();
        if (b < 0) { remaining = 0; return -1; }
        --remaining;
        return b;
    }

    int64_t read(uint8_t* buf, const size_t count) override {
        if (count == 0) return 0;
        if (remaining <= 0) return -1;
        const auto want = static_cast<size_t>(std::min<int64_t>(count, remaining));
        const int64_t n = in->read(buf, want);
        if (n > 0) remaining -= n;
        else if (n < 0) remaining = 0;
        return n;
    }

    int64_t available() override { return remaining; }

    void close() override { remaining = 0; }
};