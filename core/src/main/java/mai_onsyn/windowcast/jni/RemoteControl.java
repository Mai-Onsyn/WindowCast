package mai_onsyn.windowcast.jni;

public class RemoteControl {
    public static native boolean buildConnection(String host, int port);

    public static native boolean isConnected();

    public static native void closeConnection();

    public static native String listWindows();

    public static native String queryWindow(long hwnd);

    public static native String queryActive(long hwnd);
}
