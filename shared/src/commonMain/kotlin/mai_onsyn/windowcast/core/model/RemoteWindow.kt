package mai_onsyn.windowcast.core.model

/**
 * 被控端（远程主机）上的一个顶层窗口。
 *
 * 由 native 侧枚举后经 JNI 传上来；Compose 只负责展示与选择，不持有窗口本身。
 *
 * @property hwnd Win32 窗口句柄（HWND 指针值），打开远程控制时原样回传给 native
 * @property title 窗口标题（GetWindowText）
 * @property processName 所属进程名（如 `notepad.exe`）
 * @property pid 所属进程 ID
 */
data class RemoteWindow(
    val hwnd: Long,
    val title: String,
    val processName: String,
    val pid: Int,
) {
    /** 句柄的十六进制显示文本，如 `0x00010A2C` */
    val hwndText: String
        get() = "0x" + hwnd.toULong().toString(16).uppercase().padStart(8, '0')
}
