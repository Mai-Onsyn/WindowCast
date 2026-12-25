module;
#include <bit>
#include <cstdint>
#include <cstring>
#include <memory>
export module net.Package;
import stream.DataInputStream;
import stream.ByteInputStream;
import stream.InputStream;
import net.Command;
import util.Logger;

export struct Package {
    Command cmd;
    int32_t pkgLen;
    std::shared_ptr<DataInputStream> dataInput;
};

constexpr size_t PACKAGE_HEADER_SIZE = 6;

void writeHeaderBytes(uint8_t* dst, const uint16_t cmd, const int32_t pkgLen) {
    uint16_t cmdBE = cmd;
    uint32_t lenBE = std::bit_cast<uint32_t>(pkgLen);
    if constexpr (std::endian::native == std::endian::little) {
        cmdBE = std::byteswap(cmdBE);
        lenBE = std::byteswap(lenBE);
    }
    std::memcpy(dst, &cmdBE, sizeof(cmdBE));
    std::memcpy(dst + sizeof(cmdBE), &lenBE, sizeof(lenBE));
}

void readHeaderBytes(const uint8_t* src, uint16_t& cmd, int32_t& pkgLen) {
    uint16_t cmdBE = 0;
    uint32_t lenBE = 0;
    std::memcpy(&cmdBE, src, sizeof(cmdBE));
    std::memcpy(&lenBE, src + sizeof(cmdBE), sizeof(lenBE));
    if constexpr (std::endian::native == std::endian::little) {
        cmdBE = std::byteswap(cmdBE);
        lenBE = std::byteswap(lenBE);
    }
    cmd = cmdBE;
    pkgLen = std::bit_cast<int32_t>(lenBE);
}

class PackageInputStream final : public InputStream {
    Package pkg;
    uint8_t header[PACKAGE_HEADER_SIZE]{};
    int64_t pos = 0;
    bool closed = false;
public:
    explicit PackageInputStream(const Package& pkg) : pkg(pkg) {
        writeHeaderBytes(header, static_cast<uint16_t>(pkg.cmd), pkg.pkgLen);
    }

    void close() override {
        closed = true;
    }

    int read() override {
        if (closed) return -1;
        if (pos < static_cast<int64_t>(PACKAGE_HEADER_SIZE)) return header[pos++];
        return pkg.dataInput ? pkg.dataInput->read() : -1;
    }

    int64_t read(uint8_t* buffer, const size_t count) override {
        if (count == 0) return 0;
        if (closed) return -1;

        size_t total = 0;
        while (pos < static_cast<int64_t>(PACKAGE_HEADER_SIZE) && total < count) {
            buffer[total++] = header[pos++];
        }
        if (total == count) return static_cast<int64_t>(total);
        if (!pkg.dataInput) return total > 0 ? static_cast<int64_t>(total) : -1;

        const int64_t n = pkg.dataInput->read(buffer + total, count - total);
        if (n > 0) total += static_cast<size_t>(n);
        else if (total == 0) return n;
        return static_cast<int64_t>(total);
    }

    int64_t available() override {
        if (closed) return 0;
        const int64_t headerLeft = static_cast<int64_t>(PACKAGE_HEADER_SIZE) - pos;
        return (headerLeft > 0 ? headerLeft : 0) + (pkg.dataInput ? pkg.dataInput->available() : 0);
    }
};

export namespace PackageEncoder {

    DataInputStream encodePackage(const Command cmd, uint8_t* data, const size_t len) {
        const auto pkgLen = static_cast<int32_t>(len);
        auto* byteInput = new ByteInputStream(data, len);
        auto body = std::make_shared<DataInputStream>(*byteInput, static_cast<int64_t>(pkgLen), true);

        Package pkg{cmd, pkgLen, body};
        auto* pkgInput = new PackageInputStream(pkg);
        return DataInputStream(*pkgInput, static_cast<int64_t>(PACKAGE_HEADER_SIZE) + pkgLen, true);
    }

    DataInputStream encodePackage(const Command cmd, InputStream& data, const int64_t len) {
        const auto pkgLen = static_cast<int32_t>(len);
        auto body = std::make_shared<DataInputStream>(data, len);

        Package pkg{cmd, pkgLen, body};
        auto* pkgInput = new PackageInputStream(pkg);
        return DataInputStream(*pkgInput, static_cast<int64_t>(PACKAGE_HEADER_SIZE) + len, true);
    }

}

export namespace PackageDecoder {
    Package decodePackage(InputStream& dataInput) {
        uint8_t header[PACKAGE_HEADER_SIZE]{};
        if (!dataInput.readExact(header, PACKAGE_HEADER_SIZE)) {
            Log::error("Failed to read package header");
            return Package{Command{}, 0, nullptr};
        }

        uint16_t rawCmd = 0;
        int32_t pkgLen = 0;
        readHeaderBytes(header, rawCmd, pkgLen);
        if (pkgLen < 0) {
            Log::error("Invalid package length: %d", pkgLen);
            return Package{Command{}, 0, nullptr};
        }

        auto body = std::make_shared<DataInputStream>(dataInput, static_cast<int64_t>(pkgLen));
        return Package{static_cast<Command>(rawCmd), pkgLen, std::move(body)};
    }

}
