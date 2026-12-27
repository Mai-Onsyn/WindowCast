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
    // 保证窗口尺寸/客户区坐标使用物理像素，与 WGC 帧尺寸一致
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // HWND hwnd = FindWindow(nullptr, "Windows 10 19044 LTSC - VMware Workstation");
    // if (hwnd == nullptr) return -1;

    SocketServer server{"0.0.0.0", 36676};
    server.start();

    do {
        Thread::sleep(1000);
    }
    while (server.isRunning());

}
