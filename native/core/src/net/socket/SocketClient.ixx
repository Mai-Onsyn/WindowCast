module;
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iostream>
#include <string>
#include <utility>
#pragma comment(lib, "ws2_32.lib")
export module net.SocketClient;

export using std::string;

export class SocketClient {
    string host;
    uint16_t port;

    SOCKET sock;
    sockaddr_in serverAddr;


public:
    explicit SocketClient(string host, const int port): host(std::move(host)), port(port) {}

    static bool initializeWinSocks() {
        WSADATA wsaData;
        if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
            std::cerr << "WSAStartup failed\n";
            return false;
        }
        return true;
    }
};
