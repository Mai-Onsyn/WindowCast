#include "mai_onsyn_windowcast_jni_TestConnection.h"
#include <jni.h>
#include <cstdint>
#include <string>
import net.socket.SocketConnection;
import util.Thread;

int jm() {
    SocketConnection::initializeWinSocks();

    SocketConnection conn{"127.0.0.1", 36676};

    StopToken st;
    conn.connect(st);

    std::string str = "Hello world";
    conn.outputStream().write(reinterpret_cast<const uint8_t*>(str.c_str()), str.size(), st);
    std::string stop = "close";
    conn.outputStream().write(reinterpret_cast<const uint8_t*>(stop.c_str()), stop.size(), st);

    conn.close();

    SocketConnection::shutdownWinSocks();
    return 0;
}

JNIEXPORT void JNICALL Java_mai_1onsyn_windowcast_jni_TestConnection_test(JNIEnv *, jobject) {
    jm();
}