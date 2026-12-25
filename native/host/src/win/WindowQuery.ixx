module;
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dwmapi.h>
#include <cstdint>
#include <string>
#include <vector>
#pragma comment(lib, "dwmapi.lib")
export module win.WindowQuery;

export struct WindowInfo {
    uint64_t hwnd = 0;
    std::string title;
    std::string className;
    uint32_t processId = 0;
    std::string processName;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    bool minimized = false;
};

static HWND toHwnd(const uint64_t value) {
    return reinterpret_cast<HWND>(static_cast<uintptr_t>(value));
}

static std::string wideToUtf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int len = WideCharToMultiByte(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string result(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), len, nullptr, nullptr);
    return result;
}

static std::wstring getWindowText(const HWND hwnd) {
    const int len = GetWindowTextLengthW(hwnd);
    if (len <= 0) return {};
    std::wstring text(static_cast<size_t>(len) + 1, L'\0');
    const int n = GetWindowTextW(hwnd, text.data(), len + 1);
    if (n <= 0) return {};
    text.resize(static_cast<size_t>(n));
    return text;
}

static std::wstring getClassName(const HWND hwnd) {
    wchar_t buffer[256]{};
    const int n = GetClassNameW(hwnd, buffer, 256);
    return n > 0 ? std::wstring(buffer, static_cast<size_t>(n)) : std::wstring{};
}

static std::string getProcessName(const uint32_t processId) {
    const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (!process) return {};

    wchar_t path[1024]{};
    DWORD size = 1024;
    const bool ok = QueryFullProcessImageNameW(process, 0, path, &size);
    CloseHandle(process);
    if (!ok) return {};

    std::wstring full(path, size);
    const auto pos = full.find_last_of(L"\\/");
    if (pos != std::wstring::npos) full = full.substr(pos + 1);
    return wideToUtf8(full);
}

static bool isCloaked(const HWND hwnd) {
    BOOL cloaked = FALSE;
    const HRESULT hr = DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    return SUCCEEDED(hr) && cloaked;
}

static void fillWindowInfo(const HWND hwnd, WindowInfo& info) {
    info.hwnd = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(hwnd));
    info.title = wideToUtf8(getWindowText(hwnd));
    info.className = wideToUtf8(getClassName(hwnd));

    DWORD processId = 0;
    GetWindowThreadProcessId(hwnd, &processId);
    info.processId = processId;
    info.processName = getProcessName(processId);

    RECT rect{};
    if (GetWindowRect(hwnd, &rect)) {
        info.x = rect.left;
        info.y = rect.top;
        info.width = rect.right - rect.left;
        info.height = rect.bottom - rect.top;
    }
    info.minimized = IsIconic(hwnd) != FALSE;
}

static BOOL CALLBACK enumWindowsProc(const HWND hwnd, const LPARAM lParam) {
    if (!IsWindowVisible(hwnd)) return TRUE;
    if (isCloaked(hwnd)) return TRUE;
    if (GetWindowTextLengthW(hwnd) == 0) return TRUE;
    if ((GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0) return TRUE;

    DWORD processId = 0;
    GetWindowThreadProcessId(hwnd, &processId);
    if (processId == GetCurrentProcessId()) return TRUE;

    auto* windows = reinterpret_cast<std::vector<WindowInfo>*>(lParam);
    WindowInfo info;
    fillWindowInfo(hwnd, info);
    windows->push_back(std::move(info));
    return TRUE;
}

export namespace WindowQuery {
    bool exists(const uint64_t hwndValue) {
        const HWND hwnd = toHwnd(hwndValue);
        return hwnd != nullptr && IsWindow(hwnd);
    }

    bool capturable(const uint64_t hwndValue) {
        const HWND hwnd = toHwnd(hwndValue);
        if (!hwnd || !IsWindow(hwnd)) return false;
        if (!IsWindowVisible(hwnd)) return false;
        if (IsIconic(hwnd)) return false;
        if (isCloaked(hwnd)) return false;

        RECT rect{};
        if (!GetWindowRect(hwnd, &rect)) return false;
        return rect.right > rect.left && rect.bottom > rect.top;
    }

    bool query(const uint64_t hwndValue, WindowInfo& info) {
        const HWND hwnd = toHwnd(hwndValue);
        if (!hwnd || !IsWindow(hwnd)) return false;
        fillWindowInfo(hwnd, info);
        return true;
    }

    std::vector<WindowInfo> listWindows() {
        std::vector<WindowInfo> windows;
        EnumWindows(enumWindowsProc, reinterpret_cast<LPARAM>(&windows));
        return windows;
    }
}
