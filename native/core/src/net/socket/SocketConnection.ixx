module;
#include <winsock2.h>
#include <ws2tcpip.h>
#include <cstdint>
#include <iostream>
#pragma comment(lib, "ws2_32.lib")
export module net.socket.SocketConnection;

/**
 * @return 0 = success; -1 = error; 1 = closed
 */
export int sendAll(SOCKET sock, uint8_t* buf, const size_t len) {
    size_t total_sent = 0;
    while (total_sent < len) {
        int sent = ::send(sock, reinterpret_cast<const char*>(buf + total_sent), len - total_sent, 0);
        if (sent == SOCKET_ERROR) {
            std::cerr << "send failed, err=" << WSAGetLastError() << "\n";
            return -1;
        }
        if (sent == 0) return 1;
        total_sent += sent;
    }
    return 0;
}

export bool receiveAll(SOCKET sock, uint8_t* buf, const size_t n) {
    size_t got = 0;
    while (got < n) {
        int r = recv(sock, reinterpret_cast<char*>(buf + got), static_cast<int>(n - got), 0);
        if (r == 0) return false;
        if (r == SOCKET_ERROR) return false;
        got += r;
    }
    return true;
}