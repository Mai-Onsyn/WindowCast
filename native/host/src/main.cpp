#include <AsyncInfo.h>
#include <cstdio>
#include <string>
#include <iostream>
import util.Thread;
import server.SocketServer;
import net.socket.SocketConnection;

int main() {
    // HWND hwnd = FindWindow(nullptr, "Windows 10 19044 LTSC - VMware Workstation");
    // if (hwnd == nullptr) return -1;

    SocketServer server{"0.0.0.0", 36676};
    server.start();

    do {
        Thread::sleep(1000);
    }
    while (server.isRunning());

}
