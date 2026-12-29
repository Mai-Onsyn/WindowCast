package mai_onsyn.windowcast.jni;

public class WindowApplication {
    /**
     * 请求远端开始采集指定窗口（发送 START_WINDOW_CAST）。
     */
    public static native boolean startWindowCast(long hwnd);

    /**
     * 请求远端停止采集指定窗口（发送 STOP_WINDOW_CAST）。
     */
    public static native boolean stopWindowCast(long hwnd);

    /**
     * 创建并启动一个远程画面窗口，返回 native 句柄；失败返回 0。
     */
    public static native long create(long hwnd, String title, int width, int height);

    /**
     * 请求关闭并回收句柄（阻塞直到窗口线程退出）。
     */
    public static native void close(long handle);

    /**
     * 窗口线程侧是否仍处于打开状态（用户点窗口关闭按钮后会变为 false）。
     */
    public static native boolean isOpen(long handle);
}
