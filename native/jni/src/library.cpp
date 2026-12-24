#include <bit>
#include "mai_onsyn_windowcast_jni_TestConnection.h"
#include <jni.h>
#include <cstdint>
#include <string>
import net.socket.SocketConnection;
import util.Thread;
import util.Logger;
import net.Package;
import net.Command;
import stream.DataInputStream;
import stream.OutputStream;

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

    // 先用 QUERY_HWND 顶着发一条 Hello world
    std::string payload = "Hello world";
    DataInputStream queryPkg = PackageEncoder::encodePackage(
        Command::QUERY_HWND,
        reinterpret_cast<uint8_t*>(payload.data()),
        payload.size());
    if (!sendPackage(conn, queryPkg)) {
        Log::error("Failed to send QUERY_HWND package");
    }

    // 再发一条 CLOSE 让服务端退出该连接的循环
    DataInputStream closePkg = PackageEncoder::encodePackage(Command::CLOSE, nullptr, 0);
    if (!sendPackage(conn, closePkg)) {
        Log::error("Failed to send CLOSE package");
    }

    conn.close();
    SocketConnection::shutdownWinSocks();
    return 0;
}

JNIEXPORT void JNICALL Java_mai_1onsyn_windowcast_jni_TestConnection_test(JNIEnv *, jobject) {
    jm();
}
