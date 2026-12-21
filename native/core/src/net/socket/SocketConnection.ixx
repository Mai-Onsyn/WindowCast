module;
#include <winsock2.h>
#include <ws2tcpip.h>
#include <cstdint>
#include <string>
#include <bit>
#include <algorithm>
#pragma comment(lib, "ws2_32.lib")
export module net.socket.SocketConnection;
import util.Logger;

using std::string;

export class SocketOutputStream {
    SOCKET sock = INVALID_SOCKET;
public:
    explicit SocketOutputStream(const SOCKET sock) : sock(sock) {}
    SocketOutputStream(const SocketOutputStream&) = delete;
    SocketOutputStream& operator=(const SocketOutputStream&) = delete;
    SocketOutputStream() = default;

    void bindSocket(const SOCKET s) { sock = s; }

    int32_t write(const uint8_t* data, const int32_t len) const {
        if (len == 0) return 0;

        auto writeFully = [&](const uint8_t* data_, int32_t len_) -> bool {
            int32_t totalSent = 0;
            while (totalSent < len_) {
                int sent = ::send(sock, reinterpret_cast<const char*>(data_ + totalSent), len_ - totalSent, 0);
                if (sent <= 0) {
                    Log::error("Failed to send data, error = %d",sent == 0 ? 0 : WSAGetLastError());
                    return false;
                }
                totalSent += sent;
            }
            return true;
        };

        int32_t netLength = len;
        if constexpr (std::endian::native == std::endian::little) {
            netLength = std::byteswap(netLength);
        }

        if (!writeFully(reinterpret_cast<const uint8_t*>(&netLength), 4))
            return -1;

        if (!writeFully(data, len))
            return -1;

        return len;
    }
};

export class SocketInputStream {
    SOCKET sock = INVALID_SOCKET;
    int32_t remaining = -1;
public:
    explicit SocketInputStream(const SOCKET sock) : sock(sock) {}
    SocketInputStream(const SocketInputStream&) = delete;
    SocketInputStream& operator=(const SocketInputStream&) = delete;
    SocketInputStream() = default;

    void bindSocket(const SOCKET s) {
        sock = s;
        remaining = -1;
    }

    bool touchEnd() const { return remaining == 0; }

    int32_t read(uint8_t* buffer, const int32_t len) {
        if (len == 0) return 0;

        auto readFully = [&](uint8_t* data, const int32_t size) -> bool {
            int32_t received = 0;
            while (received < size) {
                int ret = recv(sock, reinterpret_cast<char*>(data + received), size - received, 0);
                if (ret <= 0) {
                    Log::error("Failed to read data, error = %d", ret == 0 ? 0 : WSAGetLastError());
                    return false;
                }
                received += ret;
            }
            return true;
        };

        if (remaining <= 0) {
            int32_t netLength = 0;
            if (!readFully(reinterpret_cast<uint8_t*>(&netLength), 4)) return -1;

            if constexpr (std::endian::native == std::endian::little) {
                netLength = std::byteswap(netLength);
            }

            remaining = netLength;
            if (remaining == 0) return 0;
        }

        const int32_t toRead = min(len, remaining);

        if (!readFully(buffer, toRead)) return -1;
        remaining -= toRead;

        return toRead;
    }
};

export class SocketConnection {
    string host;
    uint16_t port;

    SOCKET sock = INVALID_SOCKET;
    SocketInputStream is;
    SocketOutputStream os;

    sockaddr_in serverAddr{};
    bool connected = false;

    bool resolveAddress() {
        serverAddr = {};
        serverAddr.sin_family = AF_INET;
        serverAddr.sin_port = htons(port);
        if (inet_pton(AF_INET, host.c_str(), &serverAddr.sin_addr) == 1)
            return true;

        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_protocol = IPPROTO_TCP;
        addrinfo* res = nullptr;
        if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || res == nullptr) {
            Log::error("Failed to resolve host: %s", host.c_str());
            return false;
        }
        serverAddr.sin_addr = reinterpret_cast<sockaddr_in*>(res->ai_addr)->sin_addr;
        freeaddrinfo(res);
        return true;
    }

    void attach(const SOCKET s) {
        is.bindSocket(s);
        os.bindSocket(s);
        connected = true;
    }

public:
    SocketConnection(const string& host, const uint16_t port): host(host), port(port) {}
    SocketConnection(const SocketConnection&) = delete;
    SocketConnection& operator=(const SocketConnection&) = delete;

    ~SocketConnection() { close(); }

    SocketInputStream& inputStream() { return is; }
    SocketOutputStream& outputStream() { return os; }

    bool connect() {
        if (connected) return true;

        sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock == INVALID_SOCKET) {
            Log::error("Failed to create socket, error = %d", WSAGetLastError());
            return false;
        }

        if (!resolveAddress()) {
            closesocket(sock);
            sock = INVALID_SOCKET;
            return false;
        }

        if (::connect(sock, reinterpret_cast<const sockaddr*>(&serverAddr), sizeof(serverAddr)) == SOCKET_ERROR) {
            Log::error("Failed to connect to %s:%u, error = %d", host.c_str(), port, WSAGetLastError());
            closesocket(sock);
            sock = INVALID_SOCKET;
            return false;
        }

        attach(sock);
        Log::info("Connected to %s:%u", host.c_str(), port);
        return true;
    }

    bool listen() {
        if (connected) return true;

        sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock == INVALID_SOCKET) {
            Log::error("Failed to create listen socket, error = %d", WSAGetLastError());
            return false;
        }

        const bool reuse = TRUE;
        setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

        sockaddr_in bindAddr{};
        bindAddr.sin_family = AF_INET;
        bindAddr.sin_port = htons(port);
        bindAddr.sin_addr.s_addr = htonl(INADDR_ANY);
        if (inet_pton(AF_INET, host.c_str(), &bindAddr.sin_addr) != 1) {
            bindAddr.sin_addr.s_addr = htonl(INADDR_ANY);
        }

        if (bind(sock, reinterpret_cast<const sockaddr*>(&bindAddr), sizeof(bindAddr)) == SOCKET_ERROR) {
            Log::error("Failed to bind on port %u, error = %d", port, WSAGetLastError());
            close();
            return false;
        }

        if (::listen(sock, SOMAXCONN) == SOCKET_ERROR) {
            Log::error("Failed to listen on port %u, error = %d", port, WSAGetLastError());
            close();
            return false;
        }

        Log::info("Listening on %s:%u", host.c_str(), port);

        sockaddr_in clientAddr{};
        int clientAddrLen = sizeof(clientAddr);
        SOCKET client;
        do {
            client = accept(sock, reinterpret_cast<sockaddr*>(&clientAddr), &clientAddrLen);
        } while (client == INVALID_SOCKET && WSAGetLastError() == WSAEINTR);

        if (client == INVALID_SOCKET) {
            Log::error("Failed to accept connection, error = %d", WSAGetLastError());
            close();
            return false;
        }

        closesocket(sock);
        sock = client;

        char ipBuf[INET_ADDRSTRLEN]{};
        inet_ntop(AF_INET, &clientAddr.sin_addr, ipBuf, sizeof(ipBuf));
        attach(sock);
        Log::info("Accepted connection from %s:%u", ipBuf, ntohs(clientAddr.sin_port));
        return true;
    }

    void close() {
        if (sock != INVALID_SOCKET) {
            closesocket(sock);
            sock = INVALID_SOCKET;
        }
        connected = false;
    }

    static bool initializeWinSocks() {
        WSADATA wsaData;
        if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
            Log::error("WSAStartup failed");
            return false;
        }
        return true;
    }

    static void shutdownWinSocks() {
        WSACleanup();
    }
};