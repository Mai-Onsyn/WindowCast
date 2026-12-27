import mai_onsyn.windowcast.jni.MonitorWindow
import mai_onsyn.windowcast.jni.RemoteControl
import mai_onsyn.windowcast.jni.TestConnection
import mai_onsyn.windowcast.jni.WindowApplication
import kotlin.test.Test
import kotlin.test.assertFalse
import kotlin.test.assertNotEquals
import kotlin.test.assertTrue

class SocketTest {
    private val host = "192.168.44.132"
    private val port = 36676

    @Test
    fun testSocket() {
        System.loadLibrary("../native/binaries/window_cast_jni")

        val con = TestConnection()
        con.test()
    }

    /**
     * 完整链路冒烟测试：
     * 连接 Host -> 拉窗口列表 -> 选一个可共享窗口 -> START_WINDOW_CAST
     * -> 创建远程画面窗口（JNI 窗口线程）-> 保持一段时间 -> 关闭窗口 -> 停止共享 -> 断开连接
     *
     * 运行前先在 native/binaries 下启动 window_cast_host.exe。
     */
    @Test
    fun testRemoteWindow() {
        System.loadLibrary("../native/binaries/window_cast_jni")

        assertTrue(
            RemoteControl.buildConnection(host, port),
            "无法连接到 $host:$port，请先启动 window_cast_host.exe"
        )
        assertTrue(RemoteControl.isConnected(), "连接后 isConnected 应为 true")

        var hwnd = 0L
        var handle = 0L
        try {
            val windowsJson = RemoteControl.listWindows()
            println("[test] windows: $windowsJson")
            assertTrue(windowsJson.isNotBlank(), "listWindows 返回为空（连接是否已断？）")

            val candidates = extractHwnds(windowsJson)
            assertTrue(candidates.isNotEmpty(), "远端窗口列表为空，没有可测试的窗口")

            val capturable = candidates.filter { candidate ->
                val active = RemoteControl.queryActive(candidate)
                println("[test] queryActive($candidate): $active")
                Regex("\"capturable\"\\s*:\\s*true").containsMatchIn(active)
            }
            val pool = capturable.ifEmpty { candidates }

            // 优先选普通的大窗口，避开系统对话框（例如安全警报，WGC 捕获它容易异常）
            hwnd = pool.firstOrNull { candidate ->
                val info = RemoteControl.queryWindow(candidate)
                val isDialog = Regex("\"className\"\\s*:\\s*\"#32770\"").containsMatchIn(info)
                val width = Regex("\"width\"\\s*:\\s*(\\d+)").find(info)?.groupValues?.get(1)?.toIntOrNull() ?: 0
                val height = Regex("\"height\"\\s*:\\s*(\\d+)").find(info)?.groupValues?.get(1)?.toIntOrNull() ?: 0
                !isDialog && width >= 200 && height >= 200
            } ?: pool.first()

            println("[test] selected hwnd=$hwnd, queryWindow: ${RemoteControl.queryWindow(hwnd)}")

            assertTrue(MonitorWindow.start(hwnd), "START_WINDOW_CAST 失败，hwnd=$hwnd")
            println("[test] window cast started for hwnd=$hwnd")

            handle = WindowApplication.create(hwnd, "WindowCast Test", 1280, 720)
            assertNotEquals(0L, handle, "WindowApplication.create 失败（窗口初始化或 GLFW 创建失败）")
            println("[test] display window created, handle=$handle")

            // 保持窗口打开，期间 fetch 线程持续拉帧、窗口线程渲染
            val keepMillis = 10_000_000L
            val deadline = System.currentTimeMillis() + keepMillis
            var elapsed = 0L
            while (System.currentTimeMillis() < deadline) {
                Thread.sleep(500)
                elapsed += 500
                val open = WindowApplication.isOpen(handle)
                if (elapsed % 1000L == 0L) {
                    println("[test] +${elapsed}ms isOpen=$open")
                }
                if (!open) {
                    println("[test] 窗口被用户关闭（或窗口线程退出），退出等待")
                    break
                }
            }
        } finally {
            if (handle != 0L) {
                WindowApplication.close(handle)
                assertFalse(WindowApplication.isOpen(handle), "close 后句柄不应再处于打开状态")
                println("[test] display window closed")
            }
            if (hwnd != 0L) {
                assertTrue(MonitorWindow.close(hwnd), "STOP_WINDOW_CAST 失败，hwnd=$hwnd")
                println("[test] window cast stopped")
            }
            RemoteControl.closeConnection()
            assertFalse(RemoteControl.isConnected(), "断开连接后 isConnected 应为 false")
            println("[test] connection closed")
        }
    }

    private fun extractHwnds(json: String): List<Long> =
        Regex("\"hwnd\"\\s*:\\s*(\\d+)")
            .findAll(json)
            .map { it.groupValues[1].toLong() }
            .toList()
}
