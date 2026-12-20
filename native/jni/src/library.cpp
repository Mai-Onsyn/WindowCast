#include "mai_onsyn_windowcast_jni_TestConnection.h"
#include <jni.h>
#include <iostream>

import net.SocketClient;

JNIEXPORT void JNICALL Java_mai_1onsyn_windowcast_jni_TestConnection_test(JNIEnv *, jobject) {
    if (!SocketClient::initializeWinSocks())
        std::cout << "error initializing sockets" << std::endl;
    else std::cout << "initialized sockets" << std::endl;

    SocketClient client{"127.0.0.1", 36676};
}