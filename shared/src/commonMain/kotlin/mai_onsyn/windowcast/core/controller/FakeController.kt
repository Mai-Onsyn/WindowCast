package mai_onsyn.windowcast.core.controller

import androidx.compose.runtime.State
import androidx.compose.runtime.mutableStateOf
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import mai_onsyn.windowcast.core.model.ConnectionConfig
import mai_onsyn.windowcast.core.model.RemoteWindow
import kotlin.random.Random

/**
 * 控制器的临时假数据实现（native / JNI 接通前的占位）。
 *
 * 行为与真实实现保持同一套契约：
 * - 连接有握手延迟，密码错误进入 [ConnectionState.ERROR]
 * - 连接成功后枚举窗口列表，刷新会重新枚举
 * - 运行程序会往窗口列表里追加一个新窗口
 * - 打开远程控制只校验窗口存在（真实实现由 native 拉起 GLFW 窗口）
 */
class FakeController(
    private val connectDelayMs: Long = 500L,
    private val refreshDelayMs: Long = 300L,
    private val launchDelayMs: Long = 400L,
    private val random: Random = Random.Default,
) : Controller {

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)

    private val _state = mutableStateOf(ConnectionState.DISCONNECTED)
    private val _errorMessage = mutableStateOf<String?>(null)
    private val _windows = mutableStateOf<List<RemoteWindow>>(emptyList())
    private val _controlledHwnds = mutableStateOf<Set<Long>>(emptySet())

    override val state: State<ConnectionState> get() = _state
    override val errorMessage: State<String?> get() = _errorMessage
    override val windows: State<List<RemoteWindow>> get() = _windows
    override val controlledHwnds: State<Set<Long>> get() = _controlledHwnds

    private var connectJob: Job? = null
    private var refreshJob: Job? = null

    /** 本次连接期间通过「运行程序」启动出的窗口，刷新时要保留 */
    private val launchedWindows = mutableListOf<RemoteWindow>()

    private var nextHwnd: Long = 0x00050E00L

    override fun connect(config: ConnectionConfig) {
        // 正在连接或已连接时忽略重复点击
        if (_state.value == ConnectionState.CONNECTING || _state.value == ConnectionState.CONNECTED) return

        val host = config.host.trim()
        if (host.isEmpty()) {
            fail("请输入主机地址")
            return
        }
        if (config.port !in 1..65535) {
            fail("端口需在 1~65535 之间")
            return
        }
        if (config.password.isEmpty()) {
            fail("请输入连接密码")
            return
        }

        _errorMessage.value = null
        _windows.value = emptyList()
        _state.value = ConnectionState.CONNECTING

        connectJob?.cancel()
        connectJob = scope.launch {
            delay(connectDelayMs)

            // 握手阶段：模拟密码校验
            if (config.password == WRONG_PASSWORD) {
                fail("密码错误，被控端拒绝连接")
                return@launch
            }

            _state.value = ConnectionState.CONNECTED
            loadWindows()
        }
    }

    override fun disconnect() {
        connectJob?.cancel()
        refreshJob?.cancel()
        _state.value = ConnectionState.DISCONNECTED
        _errorMessage.value = null
        _windows.value = emptyList()
        _controlledHwnds.value = emptySet()
        launchedWindows.clear()
    }

    override fun refreshWindows() {
        if (_state.value != ConnectionState.CONNECTED) return
        refreshJob?.cancel()
        refreshJob = scope.launch {
            delay(refreshDelayMs)
            if (_state.value != ConnectionState.CONNECTED) return@launch
            loadWindows()
        }
    }

    override fun launchProgram(path: String) {
        if (_state.value != ConnectionState.CONNECTED) return
        val trimmed = path.trim()
        if (trimmed.isEmpty()) return

        scope.launch {
            delay(launchDelayMs)
            if (_state.value != ConnectionState.CONNECTED) return@launch

            val exeName = trimmed.substringAfterLast('\\').substringAfterLast('/')
            val window = RemoteWindow(
                hwnd = nextHwnd,
                title = exeName.removeSuffix(".exe"),
                processName = exeName,
                pid = random.nextInt(1000, 9999),
            )
            nextHwnd += 0x10

            launchedWindows += window
            _windows.value = _windows.value + window
        }
    }

    override fun openControl(hwnd: Long) {
        if (_state.value != ConnectionState.CONNECTED) return
        // 真实实现：经 JNI 通知 native 线程在本机拉起 GLFW 窗口；窗口不存在时直接忽略
        if (_windows.value.none { it.hwnd == hwnd }) return
        _controlledHwnds.value = _controlledHwnds.value + hwnd
    }

    override fun close() {
        scope.cancel()
    }

    /** 重新枚举窗口：演示列表 + 本次连接期间启动出的窗口 */
    private fun loadWindows() {
        _windows.value = DEMO_WINDOWS + launchedWindows
        val alive = _windows.value.mapTo(HashSet()) { it.hwnd }
        _controlledHwnds.value = _controlledHwnds.value.filterTo(HashSet()) { it in alive }
    }

    /** 输入校验、握手失败等进入 ERROR 状态 */
    private fun fail(message: String) {
        _state.value = ConnectionState.ERROR
        _errorMessage.value = message
    }

    companion object {
        /** 用这个密码可以触发模拟的「密码错误」流程，方便测试错误提示 */
        const val WRONG_PASSWORD: String = "wrong"

        private val DEMO_WINDOWS = listOf(
            RemoteWindow(0x00010A2CL, "无标题 - 记事本", "notepad.exe", 4812),
            RemoteWindow(0x00020B4FL, "WindowCast 开发文档 - Google Chrome", "chrome.exe", 9320),
            RemoteWindow(0x00031C6AL, "App.kt - Visual Studio Code", "Code.exe", 6124),
            RemoteWindow(0x00042D8BL, "文件资源管理器", "explorer.exe", 2044),
        )
    }
}
