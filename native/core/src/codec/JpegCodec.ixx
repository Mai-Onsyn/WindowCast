module;
#include <turbojpeg.h>
#include <cstddef>
#include <cstdint>
#include <limits>
export module codec.JpegCodec;

export class JpegEncoder {
    tjhandle handle = nullptr;
    unsigned char* jpegBuf = nullptr;
    unsigned long jpegSize = 0;

public:
    static constexpr int QUALITY = 80;
    // 屏幕/文字内容用 4:4:4 保持文字边缘清晰；带宽紧张时可改 TJSAMP_420
    static constexpr int SUBSAMP = TJSAMP_444;

    JpegEncoder() {
        handle = tjInitCompress();
    }

    ~JpegEncoder() {
        if (jpegBuf) tjFree(jpegBuf);
        if (handle) tjDestroy(handle);
    }

    JpegEncoder(const JpegEncoder&) = delete;
    JpegEncoder& operator=(const JpegEncoder&) = delete;

    [[nodiscard]] bool isValid() const noexcept {
        return handle != nullptr;
    }

    /**
     * 把 BGRA 像素编码为 JPEG。输入缓冲由调用方持有且在本对象生命周期内有效。
     * 成功后通过 data()/size() 取结果，下次 encode 前有效。
     */
    bool encode(const uint8_t* bgra, const int width, const int height) noexcept {
        if (!handle || !bgra || width <= 0 || height <= 0) return false;
        if (width > std::numeric_limits<int>::max() / 4) return false;

        const int pitch = width * 4;
        const int rc = tjCompress2(
            handle,
            bgra,
            width, pitch, height,
            TJPF_BGRA,
            &jpegBuf, &jpegSize,
            SUBSAMP, QUALITY,
            TJFLAG_FASTDCT);
        return rc == 0 && jpegBuf != nullptr && jpegSize > 0;
    }

    [[nodiscard]] const uint8_t* data() const noexcept {
        return jpegBuf;
    }

    [[nodiscard]] size_t size() const noexcept {
        return static_cast<size_t>(jpegSize);
    }

    [[nodiscard]] const char* lastError() const noexcept {
        if (!handle) return "jpeg encoder not initialized";
        return tjGetErrorStr2(handle);
    }
};

export class JpegDecoder {
    tjhandle handle = nullptr;

public:
    JpegDecoder() {
        handle = tjInitDecompress();
    }

    ~JpegDecoder() {
        if (handle) tjDestroy(handle);
    }

    JpegDecoder(const JpegDecoder&) = delete;
    JpegDecoder& operator=(const JpegDecoder&) = delete;

    [[nodiscard]] bool isValid() const noexcept {
        return handle != nullptr;
    }

    /** 读取 JPEG 真实宽高，用于和协议头里的尺寸做校验 */
    [[nodiscard]] bool readSize(
        const uint8_t* jpeg,
        const size_t size,
        int& width,
        int& height
    ) const noexcept {
        if (!handle || !jpeg || size == 0) return false;
        if (size > std::numeric_limits<unsigned long>::max()) return false;
        int subsamp = 0, colorspace = 0;
        return tjDecompressHeader3(
                   handle, jpeg, static_cast<unsigned long>(size),
                   &width, &height, &subsamp, &colorspace) == 0;
    }

    /** 解码到 RGBA 像素缓冲（每像素 4 字节），尺寸由调用方保证与 JPEG 一致 */
    [[nodiscard]] bool decode(
        const uint8_t* jpeg,
        const size_t size,
        uint8_t* rgba,
        const int width,
        const int height
    ) const noexcept {
        if (!handle || !jpeg || !rgba || size == 0 || width <= 0 || height <= 0) return false;
        if (width > std::numeric_limits<int>::max() / 4) return false;
        if (size > std::numeric_limits<unsigned long>::max()) return false;

        const int pitch = width * 4;
        return tjDecompress2(
                   handle,
                   jpeg, static_cast<unsigned long>(size),
                   rgba, width, pitch, height,
                   TJPF_RGBA,
                   TJFLAG_FASTDCT) == 0;
    }

    [[nodiscard]] const char* lastError() const noexcept {
        if (!handle) return "jpeg decoder not initialized";
        return tjGetErrorStr2(handle);
    }
};
