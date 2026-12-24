#include <bit>

#include "mai_onsyn_windowcast_jni_TestConnection.h"
#include <jni.h>
#include <cstdint>
#include <string>
import net.socket.SocketConnection;
import util.Thread;

int jm() {
    SocketConnection::initializeWinSocks();

    SocketConnection conn{"127.0.0.1", 36676};

    conn.connect();

    auto sendPacket = [&conn](const std::string& payload) {
        uint32_t len = static_cast<uint32_t>(payload.size());
        len = std::byteswap(len);
        conn.outputStream().write(reinterpret_cast<uint8_t*>(&len), 4);
        conn.outputStream().write(reinterpret_cast<const uint8_t*>(payload.data()), payload.size());
    };

    sendPacket("Hello world");
    sendPacket("close");

    conn.close();

    SocketConnection::shutdownWinSocks();
    return 0;
}

JNIEXPORT void JNICALL Java_mai_1onsyn_windowcast_jni_TestConnection_test(JNIEnv *, jobject) {
    jm();
}