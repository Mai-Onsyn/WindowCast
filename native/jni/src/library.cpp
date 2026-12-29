#include "mai_onsyn_windowcast_jni_RemoteControl.h"
#include "mai_onsyn_windowcast_jni_WindowApplication.h"
#include <jni.h>
#include <atomic>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <mutex>
#include <ranges>
#include <string>
#include <unordered_map>
#include <utility>
import net.socket.SocketConnection;
import client.SocketClient;
import display.WindowApplication;
import util.Thread;
import util.Logger;
import net.Package;
import net.Command;
import stream.DataInputStream;
import stream.OutputStream;

using namespace  std;

mutex SESSION_MUTEX;
shared_ptr<SocketClient> CLIENT;

shared_ptr<SocketClient> acquireClient() {
    lock_guard lock(SESSION_MUTEX);
    return CLIENT;
}

string jstringToUtf8(JNIEnv* env, jstring str) {
    if (str == nullptr) return {};
    const char* chars = env->GetStringUTFChars(str, nullptr);
    if (chars == nullptr) return {};
    string result(chars);
    env->ReleaseStringUTFChars(str, chars);
    return result;
}

jstring utf8ToJstring(JNIEnv* env, const string& str) {
    return env->NewStringUTF(str.c_str());
}

mutex WINDOWS_MUTEX;
unordered_map<jlong, unique_ptr<WindowApplication>> WINDOWS;
atomic<jlong> NEXT_WINDOW_ID{1};

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM*, void*) {
    if (!SocketConnection::GLOBAL_INITIALIZED) {
        if (!SocketConnection::initializeWinSocks()) {
            Log::error("Failed to initialize Winsock");
            return JNI_ERR;
        }
    }
    return JNI_VERSION_1_8;
}

JNIEXPORT void JNICALL JNI_OnUnload(JavaVM*, void*) {
    unordered_map<jlong, unique_ptr<WindowApplication>> windows;
    {
        lock_guard lock(WINDOWS_MUTEX);
        windows.swap(WINDOWS);
    }
    for (auto& app: windows | views::values) {
        if (app) app->close();
    }
    windows.clear();

    shared_ptr<SocketClient> client;
    {
        lock_guard lock(SESSION_MUTEX);
        client = move(CLIENT);
        CLIENT.reset();
    }
    if (client) client->stop();

    if (SocketConnection::GLOBAL_INITIALIZED) {
        SocketConnection::shutdownWinSocks();
    }
}

JNIEXPORT jboolean JNICALL Java_mai_1onsyn_windowcast_jni_RemoteControl_buildConnection
(JNIEnv* env, jclass, jstring host, jint port) {
    const string hostStr = jstringToUtf8(env, host);
    if (hostStr.empty() || port <= 0 || port > 65535) {
        return false;
    }

    try {
        auto client = make_shared<SocketClient>(hostStr, static_cast<uint16_t>(port));
        if (!client->start()) {
            Log::error("Failed to connect to %s:%d", hostStr.c_str(), static_cast<int>(port));
            return false;
        }

        shared_ptr<SocketClient> old;
        {
            lock_guard lock(SESSION_MUTEX);
            old = move(CLIENT);
            CLIENT = move(client);
        }
        if (old) old->stop();
        return true;
    } catch (const exception& e) {
        Log::error("buildConnection error: %s", e.what());
        return false;
    }
}

JNIEXPORT jboolean JNICALL Java_mai_1onsyn_windowcast_jni_RemoteControl_isConnected
(JNIEnv*, jclass) {
    auto client = acquireClient();
    return client && client->isRunning();
}

JNIEXPORT void JNICALL Java_mai_1onsyn_windowcast_jni_RemoteControl_closeConnection
(JNIEnv*, jclass) {
    shared_ptr<SocketClient> client;
    {
        lock_guard lock(SESSION_MUTEX);
        client = move(CLIENT);
        CLIENT.reset();
    }
    if (client) client->stop();
}

JNIEXPORT jstring JNICALL Java_mai_1onsyn_windowcast_jni_RemoteControl_listWindows
(JNIEnv* env, jclass) {
    auto client = acquireClient();
    if (!client) return utf8ToJstring(env, "");
    return utf8ToJstring(env, client->listWindows());
}

JNIEXPORT jstring JNICALL Java_mai_1onsyn_windowcast_jni_RemoteControl_queryWindow
(JNIEnv* env, jclass, jlong hwnd) {
    auto client = acquireClient();
    if (!client) return utf8ToJstring(env, "");
    return utf8ToJstring(env, client->queryWindow(hwnd));
}

JNIEXPORT jstring JNICALL Java_mai_1onsyn_windowcast_jni_RemoteControl_queryActive
(JNIEnv* env, jclass, jlong hwnd) {
    auto client = acquireClient();
    if (!client) return utf8ToJstring(env, "");
    return utf8ToJstring(env, client->queryActive(hwnd));
}

JNIEXPORT jboolean JNICALL Java_mai_1onsyn_windowcast_jni_WindowApplication_startWindowCast
(JNIEnv*, jclass, jlong hwnd) {
    auto client = acquireClient();
    if (!client) return false;
    return client->startWindowCast(hwnd);
}

JNIEXPORT jboolean JNICALL Java_mai_1onsyn_windowcast_jni_WindowApplication_stopWindowCast
(JNIEnv*, jclass, jlong hwnd) {
    auto client = acquireClient();
    if (!client) return false;
    return client->stopWindowCast(hwnd);
}

JNIEXPORT jlong JNICALL Java_mai_1onsyn_windowcast_jni_WindowApplication_create
(JNIEnv* env, jclass, jlong hwnd, jstring title, jint width, jint height) {
    auto client = acquireClient();
    if (!client) {
        Log::error("WindowApplication.create: not connected");
        return 0;
    }

    try {
        string titleStr = jstringToUtf8(env, title);
        if (titleStr.empty()) titleStr = "WindowCast";
        const int w = width > 0 ? width : 1280;
        const int h = height > 0 ? height : 720;

        auto app = make_unique<WindowApplication>(client, static_cast<int64_t>(hwnd), move(titleStr), w, h);
        if (!app->start()) {
            Log::error("WindowApplication.create: failed to initialize window");
            return 0;
        }

        const jlong handle = NEXT_WINDOW_ID.fetch_add(1, memory_order_relaxed);
        {
            lock_guard lock(WINDOWS_MUTEX);
            WINDOWS.emplace(handle, move(app));
        }
        return handle;
    } catch (const exception& e) {
        Log::error("WindowApplication.create error: %s", e.what());
        return 0;
    }
}

JNIEXPORT void JNICALL Java_mai_1onsyn_windowcast_jni_WindowApplication_close
(JNIEnv*, jclass, jlong handle) {
    unique_ptr<WindowApplication> app;
    {
        lock_guard lock(WINDOWS_MUTEX);
        const auto it = WINDOWS.find(handle);
        if (it == WINDOWS.end()) return;
        app = move(it->second);
        WINDOWS.erase(it);
    }
    if (app) app->close();
}

JNIEXPORT jboolean JNICALL Java_mai_1onsyn_windowcast_jni_WindowApplication_isOpen
(JNIEnv*, jclass, jlong handle) {
    lock_guard lock(WINDOWS_MUTEX);
    const auto it = WINDOWS.find(handle);
    if (it == WINDOWS.end() || !it->second) return false;
    return it->second->isOpen();
}
