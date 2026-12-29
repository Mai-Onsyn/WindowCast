#include <AsyncInfo.h>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <string>
#include <iostream>
import util.Thread;
import server.SocketServer;
import net.socket.SocketConnection;

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    SocketServer server{"0.0.0.0", 36676};
    server.start();

    do {
        Thread::sleep(1000);
    }
    while (server.isRunning());

}
