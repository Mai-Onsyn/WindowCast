#include <bit>
#include "mai_onsyn_windowcast_jni_TestConnection.h"
#include <jni.h>
#include <cstdint>
#include <string>
#include <iostream>
import net.socket.SocketConnection;
import util.Thread;
import util.Logger;
import net.Package;
import net.Command;
import stream.DataInputStream;
import stream.OutputStream;
import display.FrameBufferWindow;

static bool sendPackage(SocketConnection& conn, DataInputStream& in) {
    uint8_t buf[4096];
    while (in.available() > 0) {
        const int64_t n = in.read(buf, sizeof(buf));
        if (n <= 0) return false;
        if (conn.outputStream().write(buf, static_cast<size_t>(n)) != n) return false;
    }
    return true;
}

int jm() {
    SocketConnection::initializeWinSocks();

    SocketConnection conn{"127.0.0.1", 36676};
    if (!conn.connect()) {
        Log::error("Failed to connect to server");
        SocketConnection::shutdownWinSocks();
        return -1;
    }

    DataInputStream queryPkg = PackageEncoder::encodePackage(
        Command::REQUEST_HWND_LIST,
        nullptr,
        0);
    if (!sendPackage(conn, queryPkg)) {
        Log::error("Failed to send REQUEST_HWND_LIST package");
    }

    Package pkg = PackageDecoder::decodePackage(conn.inputStream());
    if (!pkg.dataInput) {
        Log::error("Failed to decode response");
        return -1;
    }
    uint8_t buffer[64000];
    pkg.dataInput->readExact(buffer, pkg.dataInput->available());
    buffer[pkg.dataInput->totalLength()] = '\0';
    std::cout << buffer << std::endl;

    DataInputStream closePkg = PackageEncoder::encodePackage(Command::CLOSE, nullptr, 0);
    if (!sendPackage(conn, closePkg)) {
        Log::error("Failed to send CLOSE package");
    }

    conn.close();
    SocketConnection::shutdownWinSocks();
    return 0;
}

JNIEXPORT void JNICALL Java_mai_1onsyn_windowcast_jni_TestConnection_test(JNIEnv *, jobject) {
    // auto* w = new FramebufferWindow{1280, 720, "Test"};
    //
    // if (!w->initialize()) {
    //     Log::error("Failed to initialize window");
    //     return;
    // }
    // while (!w->shouldClose()) {
    //     w->update();
    //     Thread::sleep(16);
    // }

    jm();
}
