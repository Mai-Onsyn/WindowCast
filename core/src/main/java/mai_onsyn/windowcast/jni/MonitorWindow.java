package mai_onsyn.windowcast.jni;

public class MonitorWindow {
    public static native boolean start(long hwnd);

    public static native boolean close(long hwnd);
}
