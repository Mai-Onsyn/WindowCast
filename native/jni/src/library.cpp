#include "mai_onsyn_windowcast_jni_TestConnection.h"
#include "mai_onsyn_windowcast_jni_MonitorWindow.h"
#include "mai_onsyn_windowcast_jni_RemoteControl.h"
#include "mai_onsyn_windowcast_jni_WindowApplication.h"
#include <jni.h>
#include <atomic>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <mutex>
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

// ===================== 会话（共享一个 SocketClient） =====================

namespace {
    std::mutex g_sessionMutex;
    std::shared_ptr<SocketClient> g_client;

    std::shared_ptr<SocketClient> acquireClient() {
        std::lock_guard lock(g_sessionMutex);
        return g_client;
    }

    std::string jstringToUtf8(JNIEnv* env, jstring str) {
        if (str == nullptr) return {};
        const char* chars = env->GetStringUTFChars(str, nullptr);
        if (chars == nullptr) return {};
        std::string result(chars);
        env->ReleaseStringUTFChars(str, chars);
        return result;
    }

    jstring utf8ToJstring(JNIEnv* env, const std::string& str) {
        return env->NewStringUTF(str.c_str());
    }

    // ===================== 窗口句柄注册表 =====================

    std::mutex g_windowsMutex;
    std::unordered_map<jlong, std::unique_ptr<WindowApplication>> g_windows;
    std::atomic<jlong> g_nextWindowId{1};
}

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
    std::unordered_map<jlong, std::unique_ptr<WindowApplication>> windows;
    {
        std::lock_guard lock(g_windowsMutex);
        windows.swap(g_windows);
    }
    for (auto& [id, app] : windows) {
        if (app) app->close();
    }
    windows.clear();

    std::shared_ptr<SocketClient> client;
    {
        std::lock_guard lock(g_sessionMutex);
        client = std::move(g_client);
        g_client.reset();
    }
    if (client) client->stop();

    if (SocketConnection::GLOBAL_INITIALIZED) {
        SocketConnection::shutdownWinSocks();
    }
}

// ===================== RemoteControl =====================

JNIEXPORT jboolean JNICALL Java_mai_1onsyn_windowcast_jni_RemoteControl_buildConnection
(JNIEnv* env, jclass, jstring host, jint port) {
    const std::string hostStr = jstringToUtf8(env, host);
    if (hostStr.empty() || port <= 0 || port > 65535) {
        return JNI_FALSE;
    }

    try {
        auto client = std::make_shared<SocketClient>(hostStr, static_cast<uint16_t>(port));
        if (!client->start()) {
            Log::error("Failed to connect to %s:%d", hostStr.c_str(), static_cast<int>(port));
            return JNI_FALSE;
        }

        std::shared_ptr<SocketClient> old;
        {
            std::lock_guard lock(g_sessionMutex);
            old = std::move(g_client);
            g_client = std::move(client);
        }
        if (old) old->stop();
        return JNI_TRUE;
    } catch (const std::exception& e) {
        Log::error("buildConnection error: %s", e.what());
        return JNI_FALSE;
    }
}

JNIEXPORT jboolean JNICALL Java_mai_1onsyn_windowcast_jni_RemoteControl_isConnected
(JNIEnv*, jclass) {
    auto client = acquireClient();
    return client && client->isRunning() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_mai_1onsyn_windowcast_jni_RemoteControl_closeConnection
(JNIEnv*, jclass) {
    std::shared_ptr<SocketClient> client;
    {
        std::lock_guard lock(g_sessionMutex);
        client = std::move(g_client);
        g_client.reset();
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
    return utf8ToJstring(env, client->queryWindow(static_cast<int64_t>(hwnd)));
}

JNIEXPORT jstring JNICALL Java_mai_1onsyn_windowcast_jni_RemoteControl_queryActive
(JNIEnv* env, jclass, jlong hwnd) {
    auto client = acquireClient();
    if (!client) return utf8ToJstring(env, "");
    return utf8ToJstring(env, client->queryActive(static_cast<int64_t>(hwnd)));
}

// ===================== MonitorWindow =====================

JNIEXPORT jboolean JNICALL Java_mai_1onsyn_windowcast_jni_MonitorWindow_start
(JNIEnv*, jclass, jlong hwnd) {
    auto client = acquireClient();
    if (!client) return JNI_FALSE;
    return client->startWindowCast(static_cast<int64_t>(hwnd)) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_mai_1onsyn_windowcast_jni_MonitorWindow_close
(JNIEnv*, jclass, jlong hwnd) {
    auto client = acquireClient();
    if (!client) return JNI_FALSE;
    return client->stopWindowCast(static_cast<int64_t>(hwnd)) ? JNI_TRUE : JNI_FALSE;
}

// ===================== WindowApplication =====================

JNIEXPORT jlong JNICALL Java_mai_1onsyn_windowcast_jni_WindowApplication_create
(JNIEnv* env, jclass, jlong hwnd, jstring title, jint width, jint height) {
    auto client = acquireClient();
    if (!client) {
        Log::error("WindowApplication.create: not connected");
        return 0;
    }

    try {
        std::string titleStr = jstringToUtf8(env, title);
        if (titleStr.empty()) titleStr = "WindowCast";
        const int w = width > 0 ? width : 1280;
        const int h = height > 0 ? height : 720;

        auto app = std::make_unique<WindowApplication>(client, static_cast<int64_t>(hwnd), std::move(titleStr), w, h);
        if (!app->start()) {
            Log::error("WindowApplication.create: failed to initialize window");
            return 0;
        }

        const jlong handle = g_nextWindowId.fetch_add(1, std::memory_order_relaxed);
        {
            std::lock_guard lock(g_windowsMutex);
            g_windows.emplace(handle, std::move(app));
        }
        return handle;
    } catch (const std::exception& e) {
        Log::error("WindowApplication.create error: %s", e.what());
        return 0;
    }
}

JNIEXPORT void JNICALL Java_mai_1onsyn_windowcast_jni_WindowApplication_close
(JNIEnv*, jclass, jlong handle) {
    std::unique_ptr<WindowApplication> app;
    {
        std::lock_guard lock(g_windowsMutex);
        const auto it = g_windows.find(handle);
        if (it == g_windows.end()) return;
        app = std::move(it->second);
        g_windows.erase(it);
    }
    if (app) app->close();
}

JNIEXPORT jboolean JNICALL Java_mai_1onsyn_windowcast_jni_WindowApplication_isOpen
(JNIEnv*, jclass, jlong handle) {
    std::lock_guard lock(g_windowsMutex);
    const auto it = g_windows.find(handle);
    if (it == g_windows.end() || !it->second) return JNI_FALSE;
    return it->second->isOpen() ? JNI_TRUE : JNI_FALSE;
}

// ===================== TestConnection =====================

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
    if (!SocketConnection::GLOBAL_INITIALIZED) {
        if (!SocketConnection::initializeWinSocks()) return -1;
    }

    SocketConnection conn{"127.0.0.1", 36676};
    if (!conn.connect()) {
        Log::error("Failed to connect to server");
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
    return 0;
}

JNIEXPORT void JNICALL Java_mai_1onsyn_windowcast_jni_TestConnection_test(JNIEnv*, jobject) {
    jm();
}
