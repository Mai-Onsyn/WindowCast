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
import util.Thread;
import stream.SocketStream;

using std::string;

static bool setNonBlocking(const SOCKET sock) {
    u_long mode = 1;
    return ioctlsocket(sock, FIONBIO, &mode) == 0;
}

export class SocketConnection {
    string host;
    uint16_t port = 0;

    SOCKET sock = INVALID_SOCKET;
    SocketInputStream is;
    SocketOutputStream os;
    StopToken stopToken;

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
        constexpr BOOL nodelay = TRUE;
        setsockopt(s, IPPROTO_TCP, TCP_NODELAY,
                   reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));

        is.setStopToken(stopToken);
        os.setStopToken(stopToken);
        is.bindSocket(s);
        os.bindSocket(s);
        sock = s;
        connected = true;
    }

public:
    SocketConnection() = default;
    SocketConnection(const string& host, const uint16_t port): host(host), port(port) {}
    SocketConnection(const SocketConnection&) = delete;
    SocketConnection& operator=(const SocketConnection&) = delete;

    ~SocketConnection() {
        if (connected || sock != INVALID_SOCKET) {
            close();
        }
    }

    SocketInputStream& inputStream() { return is; }
    SocketOutputStream& outputStream() { return os; }

    // 统一在操作前设置；已绑定的流立即生效，之后 attach 的流也会继承
    void setStopToken(const StopToken& token) {
        stopToken = token;
        is.setStopToken(token);
        os.setStopToken(token);
    }

    bool connect() {
        if (connected) return true;

        sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock == INVALID_SOCKET) {
            Log::error("Failed to create socket, error = %d", WSAGetLastError());
            return false;
        }

        if (!setNonBlocking(sock)) {
            Log::error("Failed to set non-blocking mode, error = %d", WSAGetLastError());
            close();
            return false;
        }

        if (!resolveAddress()) {
            close();
            return false;
        }

        if (::connect(sock, reinterpret_cast<const sockaddr*>(&serverAddr), sizeof(serverAddr)) == SOCKET_ERROR) {
            const int err = WSAGetLastError();
            if (err != WSAEWOULDBLOCK) {
                Log::error("Failed to connect to %s:%u, error = %d", host.c_str(), port, err);
                close();
                return false;
            }
            if (!waitReady(sock, true, stopToken)) {
                close();
                return false;
            }
            int optErr = 0;
            int optLen = sizeof(optErr);
            if (getsockopt(sock, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&optErr), &optLen) == SOCKET_ERROR || optErr != 0) {
                Log::error("Failed to connect to %s:%u, error = %d", host.c_str(), port, optErr);
                close();
                return false;
            }
        }

        attach(sock);
        Log::info("Connected to %s:%u", host.c_str(), port);
        return true;
    }

    bool listen() {
        if (sock != INVALID_SOCKET) return true;

        sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock == INVALID_SOCKET) {
            Log::error("Failed to create listen socket, error = %d", WSAGetLastError());
            return false;
        }

        constexpr bool reuse = TRUE;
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

        if (!setNonBlocking(sock)) {
            Log::error("Failed to set non-blocking mode, error = %d", WSAGetLastError());
            close();
            return false;
        }

        Log::info("Listening on %s:%u", host.c_str(), port);
        return true;
    }

    bool accept(SocketConnection& client) const {
        if (sock == INVALID_SOCKET) return false;

        while (!stopToken.stop_requested()) {
            if (!waitReady(sock, false, stopToken)) return false;

            sockaddr_in clientAddr{};
            int clientAddrLen = sizeof(clientAddr);
            const SOCKET clientSock = ::accept(sock, reinterpret_cast<sockaddr*>(&clientAddr), &clientAddrLen);
            if (clientSock == INVALID_SOCKET) {
                const int err = WSAGetLastError();
                if (err == WSAEWOULDBLOCK || err == WSAEINTR) continue;
                Log::error("Failed to accept connection, error = %d", err);
                return false;
            }

            if (!setNonBlocking(clientSock)) {
                Log::error("Failed to set non-blocking mode, error = %d", WSAGetLastError());
                closesocket(clientSock);
                return false;
            }

            client.setStopToken(stopToken);
            client.attach(clientSock);

            char ipBuf[INET_ADDRSTRLEN]{};
            inet_ntop(AF_INET, &clientAddr.sin_addr, ipBuf, sizeof(ipBuf));

            client.host = ipBuf;
            client.port = ntohs(clientAddr.sin_port);
            client.serverAddr = clientAddr;
            Log::info("Accepted connection from %s:%u", client.host, client.port);
            return true;
        }
        return false;
    }

    void close() {
        is.close();
        os.close();
        if (sock != INVALID_SOCKET) {
            closesocket(sock);
            sock = INVALID_SOCKET;
        }
        connected = false;
        Log::info("Closed connection: %s:%u", host, port);
    }

    inline static bool GLOBAL_INITIALIZED = false;
    static bool initializeWinSocks() {
        WSADATA wsaData;
        if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
            Log::error("WSAStartup failed");
            GLOBAL_INITIALIZED = false;
            return false;
        }
        GLOBAL_INITIALIZED = true;
        return true;
    }

    static void shutdownWinSocks() {
        WSACleanup();
        GLOBAL_INITIALIZED = false;
    }
};

// bool SocketConnection::GLOBAL_INITIALIZED = false;