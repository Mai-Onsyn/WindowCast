module;
#include <winsock2.h>
#include <ws2tcpip.h>
#include <cstdint>
#include <algorithm>
#pragma comment(lib, "ws2_32.lib")
export module stream.SocketStream;
import util.Logger;
import util.Thread;
import stream.InputStream;
import stream.OutputStream;

constexpr int SOCKET_WAIT_TIMEOUT_MS = 100;

export bool waitReady(const SOCKET sock, const bool forWrite, const StopToken& st) {
    while (!st.stop_requested()) {
        fd_set readfds, writefds, exceptfds;
        FD_ZERO(&readfds);
        FD_ZERO(&writefds);
        FD_ZERO(&exceptfds);
        if (forWrite) FD_SET(sock, &writefds);
        else FD_SET(sock, &readfds);
        FD_SET(sock, &exceptfds);

        timeval tv{};
        tv.tv_sec = SOCKET_WAIT_TIMEOUT_MS / 1000;
        tv.tv_usec = (SOCKET_WAIT_TIMEOUT_MS % 1000) * 1000;

        const int ret = ::select(0, &readfds, &writefds, &exceptfds, &tv);
        if (ret > 0) return true;
        if (ret == SOCKET_ERROR && WSAGetLastError() != WSAEINTR) return false;
    }
    return false;
}

export class SocketOutputStream : public OutputStream {
    SOCKET sock = INVALID_SOCKET;
    StopToken st;
    bool closed = false;

    int64_t writeFully(const uint8_t* data, const size_t len) const {
        size_t totalSent = 0;
        while (totalSent < len) {
            if (!waitReady(sock, true, st)) return -1;

            const int chunk = static_cast<int>(std::min<size_t>(len - totalSent, INT32_MAX));
            const int sent = ::send(sock, reinterpret_cast<const char*>(data + totalSent), chunk, 0);
            if (sent > 0) {
                totalSent += static_cast<size_t>(sent);
                continue;
            }

            const int err = WSAGetLastError();
            if (sent == SOCKET_ERROR && (err == WSAEWOULDBLOCK || err == WSAEINTR)) continue;
            Log::error("Failed to send data, error = %d", sent == 0 ? 0 : err);
            return -1;
        }
        return static_cast<int64_t>(totalSent);
    }

public:
    explicit SocketOutputStream(const SOCKET sock) : sock(sock) {}
    SocketOutputStream(const SocketOutputStream&) = delete;
    SocketOutputStream& operator=(const SocketOutputStream&) = delete;
    SocketOutputStream() = default;

    // socket 生命周期归 SocketConnection 所有，这里只重新绑定句柄
    void bindSocket(const SOCKET s) {
        sock = s;
        closed = false;
    }

    void setStopToken(const StopToken& token) { st = token; }

    int write(const uint8_t data) override {
        Log::warn("Write use batch version instead!");
        return writeFully(&data, 1) == 1 ? 0 : -1;
    }

    int64_t write(const uint8_t* data, const size_t len) override {
        if (len == 0) return 0;
        if (closed || sock == INVALID_SOCKET) return -1;
        return writeFully(data, len);
    }

    void close() override {
        if (closed) return;
        closed = true;
        if (sock != INVALID_SOCKET) ::shutdown(sock, SD_BOTH);
    }
};

export class SocketInputStream : public InputStream {
    SOCKET sock = INVALID_SOCKET;
    StopToken st;
    bool closed = false;

public:
    explicit SocketInputStream(const SOCKET sock) : sock(sock) {}
    SocketInputStream(const SocketInputStream&) = delete;
    SocketInputStream& operator=(const SocketInputStream&) = delete;
    SocketInputStream() = default;

    // socket 生命周期归 SocketConnection 所有，这里只重新绑定句柄
    void bindSocket(const SOCKET s) {
        sock = s;
        closed = false;
    }

    void setStopToken(const StopToken& token) { st = token; }

    // 读 1 字节：0..255；-1 EOF / 取消 / 错误
    int read() override {
        Log::warn("Read use batch version instead!");
        uint8_t byte = 0;
        return read(&byte, 1) == 1 ? static_cast<int>(byte) : -1;
    }

    // 阻塞直到至少读到 1 字节（或 EOF / 取消 / 错误）
    // 返回实际读到的字节数；-1 表示 EOF、取消或错误
    int64_t read(uint8_t* buffer, const size_t count) override {
        if (count == 0) return 0;
        if (closed || sock == INVALID_SOCKET) return -1;

        while (!st.stop_requested()) {
            if (!waitReady(sock, false, st)) return -1;

            const int chunk = static_cast<int>(std::min<size_t>(count, INT32_MAX));
            const int received = recv(sock, reinterpret_cast<char*>(buffer), chunk, 0);
            if (received > 0) return received;
            if (received == 0) return -1; // 对端关闭

            const int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK || err == WSAEINTR) continue;
            Log::error("Failed to read data, error = %d", err);
            return -1;
        }
        return -1; // 被取消
    }

    // 当前无阻塞可读的字节数（FIONREAD），失败返回 0
    int64_t available() override {
        if (closed || sock == INVALID_SOCKET) return 0;
        u_long bytes = 0;
        if (ioctlsocket(sock, FIONREAD, &bytes) == SOCKET_ERROR) return 0;
        return bytes;
    }

    void close() override {
        if (closed) return;
        closed = true;
        if (sock != INVALID_SOCKET) ::shutdown(sock, SD_BOTH);
    }
};
