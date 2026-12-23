#include <AsyncInfo.h>
#include <cstdio>
#include <string>
#include <iostream>
import win.WGCScreenCapture;
import util.Thread;
import win.ScreenCapture;

import server.SocketServer;
import net.socket.SocketConnection;

static bool saveBMP(const void* px, int w, int h, int pitch, const char* path)
{
    if (!px || w <= 0 || h <= 0 || pitch < w * 4) return false;

    // BMP 每行按 4 字节对齐；32bpp 时每行正好 w*4，天然满足
    const DWORD rowBytes = static_cast<DWORD>(w) * 4u;

    BITMAPFILEHEADER fh{};   // 14 字节文件头
    BITMAPINFOHEADER ih{};   // 40 字节信息头
    ih.biSize = sizeof(ih);
    ih.biWidth = w;
    ih.biHeight = -h;        // 负值 = 自顶向下存储（与 D3D 的行顺序一致，不用翻转）
    ih.biPlanes = 1;
    ih.biBitCount = 32;
    ih.biCompression = BI_RGB;                    // 不压缩
    ih.biSizeImage = rowBytes * static_cast<DWORD>(h);

    fh.bfType = 0x4D42;                           // "BM"
    fh.bfOffBits = sizeof(fh) + sizeof(ih);       // 像素数据起始偏移
    fh.bfSize = fh.bfOffBits + ih.biSizeImage;

    FILE* f = nullptr;
    if (fopen_s(&f, path, "wb") != 0 || !f) return false;

    fwrite(&fh, sizeof(fh), 1, f);
    fwrite(&ih, sizeof(ih), 1, f);

    // 逐行拷贝：跳过每行末尾 RowPitch 里的 padding
    const auto* src = static_cast<const unsigned char*>(px);
    for (int y = 0; y < h; ++y)
        fwrite(src + static_cast<size_t>(y) * static_cast<size_t>(pitch), 1, rowBytes, f);

    fclose(f);
    return true;
}

int main() {
    HWND hwnd = FindWindow(nullptr, "WorkBuddy");
    if (hwnd == nullptr) return -1;

    SocketServer server{"0.0.0.0", 36676};
    server.start();

    do {
        Thread::sleep(1000);
    }
    while (server.isRunning());

    // Thread::sleep(100000);

    // server.stop();

    // SocketConnection::shutdownWinSocks();

    // WGCScreenCapture::initializeGlobal();
    //
    // WGCScreenCapture capture{};
    // capture.initialize();
    //
    // capture.startWindowCapture(hwnd);
    //
    // Thread::sleep(1000);
    // int width, height;
    // capture.getSize(width, height);
    // CaptureResult res;
    // for (int i = 0; i < 10; i++) {
    //     auto frame = capture.getFrame(res);
    //     if (res == CaptureResult::SUCCESS) {
    //         saveBMP(frame->getBuffer(), frame->width, frame->height, frame->width * 4, ("test" + std::to_string(i) + ".bmp").c_str());
    //     } else std::cerr << "get frame failed: " << static_cast<int>(res) << std::endl;
    //     capture.releaseFrame();
    //     Thread::sleep(1000);
    // }
    //
    // capture.stop();
    // capture.dispose();
    //
    // WGCScreenCapture::shutdownGlobal();
}