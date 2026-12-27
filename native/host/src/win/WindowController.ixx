module;
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <dwmapi.h>
#include <cstdint>
#include <set>
export module win.WindowController;

export class WindowController final {
    HWND hwnd = nullptr;

    int32_t x = 0, y = 0;
    uint32_t width = 0, height = 0;

    bool buttonsDown[3] = {false, false, false};
    std::set<uint32_t> keysDown;

    bool isValidWindow() const noexcept {
        return hwnd != nullptr && IsWindow(hwnd) != FALSE;
    }

    void syncRectFromWindow() noexcept {
        if (!isValidWindow()) return;
        RECT rect{};
        if (GetWindowRect(hwnd, &rect)) {
            x = rect.left;
            y = rect.top;
            width = rect.right > rect.left ? static_cast<uint32_t>(rect.right - rect.left) : 1u;
            height = rect.bottom > rect.top ? static_cast<uint32_t>(rect.bottom - rect.top) : 1u;
        }
    }

    bool getFrameRect(RECT& frame) const noexcept {
        if (SUCCEEDED(DwmGetWindowAttribute(
                hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame)))) {
            return true;
        }
        return GetWindowRect(hwnd, &frame) != FALSE;
    }

    /**
     * 控制端传来的 (fx, fy) 是 WGC 捕获帧的图像像素坐标，帧范围是整个窗口
     * （含标题栏和边框）。换算为屏幕物理像素坐标。
     */
    bool frameToScreen(
        const int32_t fx,
        const int32_t fy,
        POINT& out
    ) const noexcept {
        if (!isValidWindow()) return false;
        RECT frame{};
        if (!getFrameRect(frame)) return false;
        const int32_t fw = frame.right - frame.left;
        const int32_t fh = frame.bottom - frame.top;
        if (fw <= 0 || fh <= 0) return false;
        if (fx < 0 || fy < 0 || fx >= fw || fy >= fh) return false;
        out.x = frame.left + fx;
        out.y = frame.top + fy;
        return true;
    }

    static void normalizeAbsolute(const POINT pt, LONG& dx, LONG& dy) noexcept {
        const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        const int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        dx = vw > 1 ? MulDiv(pt.x - vx, 65535, vw - 1) : 0;
        dy = vh > 1 ? MulDiv(pt.y - vy, 65535, vh - 1) : 0;
    }

    static bool sendInput(INPUT& input) noexcept {
        return SendInput(1, &input, sizeof(INPUT)) == 1;
    }

    /** 用 INPUT_MOUSE 把光标移到屏幕坐标 pt；附加标志用于同时触发按键/滚轮 */
    static bool sendMouse(const POINT pt, const DWORD extraFlags, const DWORD mouseData = 0) noexcept {
        INPUT input{};
        input.type = INPUT_MOUSE;
        input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | extraFlags;
        normalizeAbsolute(pt, input.mi.dx, input.mi.dy);
        input.mi.mouseData = mouseData;
        return sendInput(input);
    }

    static bool sendKeyInput(const uint32_t vk, const uint32_t scancode, const bool down) noexcept {
        INPUT input{};
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = static_cast<WORD>(vk);
        input.ki.wScan = static_cast<WORD>(scancode & 0xFF);
        DWORD flags = 0;
        if (scancode & 0x100) flags |= KEYEVENTF_EXTENDEDKEY;
        if (!down) flags |= KEYEVENTF_KEYUP;
        input.ki.dwFlags = flags;
        return sendInput(input);
    }

    void releaseAllInput() noexcept {
        for (int i = 0; i < 3; ++i) {
            if (!buttonsDown[i]) continue;
            buttonsDown[i] = false;
            DWORD flag = 0;
            if (i == 0) flag = MOUSEEVENTF_LEFTUP;
            else if (i == 1) flag = MOUSEEVENTF_RIGHTUP;
            else flag = MOUSEEVENTF_MIDDLEUP;
            INPUT input{};
            input.type = INPUT_MOUSE;
            input.mi.dwFlags = flag;
            sendInput(input);
        }
        for (const uint32_t vk : keysDown) {
            const uint32_t sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
            sendKeyInput(vk, sc, false);
        }
        keysDown.clear();
    }

public:
    enum class MouseButton : uint8_t {
        Left,
        Right,
        Middle
    };

    explicit WindowController(const HWND hwnd) noexcept : hwnd(hwnd) {
        syncRectFromWindow();
    }
    WindowController(const WindowController&) = delete;
    WindowController& operator=(const WindowController&) = delete;

    ~WindowController() {
        releaseAllInput();
    }

    bool isValid() const noexcept {
        return isValidWindow();
    }

    /**
     * 把目标窗口激活到前台：SendInput 生成的输入只会送到系统前台窗口，
     * 所以连接、点击、按键前都要确保目标在前台。
     */
    bool activate() const noexcept {
        if (!isValidWindow()) return false;
        if (IsIconic(hwnd)) {
            ShowWindow(hwnd, SW_RESTORE);
        } else if (GetForegroundWindow() != hwnd) {
            ShowWindow(hwnd, SW_SHOW);
        }
        if (GetForegroundWindow() == hwnd) return true;

        const HWND fg = GetForegroundWindow();
        const DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
        const DWORD curThread = GetCurrentThreadId();
        const bool attached =
            fgThread != 0 && fgThread != curThread &&
            AttachThreadInput(curThread, fgThread, TRUE) != FALSE;

        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
        if (GetForegroundWindow() != hwnd) {
            // 前台锁定时，模拟一次 Alt 键按下再调用 SetForegroundWindow
            INPUT alt{};
            alt.type = INPUT_KEYBOARD;
            alt.ki.wVk = VK_MENU;
            sendInput(alt);
            SetForegroundWindow(hwnd);
            alt.ki.dwFlags = KEYEVENTF_KEYUP;
            sendInput(alt);
        }
        const bool ok = GetForegroundWindow() == hwnd;

        if (attached) {
            AttachThreadInput(curThread, fgThread, FALSE);
        }
        return ok;
    }

    bool updateRect() const noexcept {
        if (!isValid()) return false;
        if (width == 0 || height == 0) return false;
        return SetWindowPos(
            hwnd, nullptr, x, y, static_cast<int>(width), static_cast<int>(height),
            SWP_NOZORDER | SWP_NOACTIVATE) != FALSE;
    }

    bool initialize(
        const int32_t px,
        const int32_t py,
        const uint32_t w,
        const uint32_t h
    ) noexcept {
        return setRect(px, py, w, h);
    }

    bool setRect(
        const int32_t px,
        const int32_t py,
        const uint32_t w,
        const uint32_t h
    ) noexcept {
        if (!isValid() || w == 0 || h == 0) return false;

        if (IsIconic(hwnd) || IsZoomed(hwnd)) {
            ShowWindow(hwnd, SW_RESTORE);
        }

        if (!SetWindowPos(
                hwnd, nullptr, px, py, static_cast<int>(w), static_cast<int>(h),
                SWP_NOZORDER | SWP_NOACTIVATE)) {
            return false;
        }
        syncRectFromWindow();
        return true;
    }

    bool move(const int32_t px, const int32_t py) noexcept {
        syncRectFromWindow();
        return setRect(px, py, width, height);
    }

    bool resize(const uint32_t w, const uint32_t h) noexcept {
        syncRectFromWindow();
        return setRect(x, y, w, h);
    }

    // fx/fy 为捕获帧图像像素坐标（整窗，含标题栏/边框）
    [[nodiscard]] bool mouseMove(
        const int32_t fx,
        const int32_t fy
    ) noexcept {
        POINT pt{};
        if (!frameToScreen(fx, fy, pt)) return false;
        return sendMouse(pt, 0);
    }

    bool mouseButton(
        const MouseButton button,
        const bool down,
        const int32_t fx,
        const int32_t fy
    ) noexcept {
        if (!isValid()) return false;
        POINT pt{};
        if (!frameToScreen(fx, fy, pt)) return false;

        int index = -1;
        DWORD flag = 0;
        switch (button) {
            case MouseButton::Left:
                index = 0;
                flag = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
                break;
            case MouseButton::Right:
                index = 1;
                flag = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
                break;
            case MouseButton::Middle:
                index = 2;
                flag = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
                break;
            default:
                return false;
        }

        if (down) {
            if (GetForegroundWindow() != hwnd) activate();
        }
        if (down) buttonsDown[index] = true;
        else buttonsDown[index] = false;

        return sendMouse(pt, flag);
    }

    [[nodiscard]] bool mouseWheel(
        const int32_t delta,    // multiples of +-120
        const int32_t fx,
        const int32_t fy
    ) noexcept {
        if (!isValid() || delta == 0) return false;
        POINT pt{};
        if (!frameToScreen(fx, fy, pt)) return false;
        return sendMouse(pt, MOUSEEVENTF_WHEEL, static_cast<DWORD>(static_cast<int32_t>(delta)));
    }

    /**
     * scancode 采用 GLFW 约定：低 8 位为扫描码，0x100 表示扩展键（E0 前缀）
     */
    [[nodiscard]] bool key(
        const uint32_t virtualKey,
        const uint32_t scancode,
        const bool down
    ) noexcept {
        if (!isValid()) return false;
        if (down) {
            if (GetForegroundWindow() != hwnd) activate();
            keysDown.insert(virtualKey);
        } else {
            keysDown.erase(virtualKey);
        }
        return sendKeyInput(virtualKey, scancode, down);
    }
};
