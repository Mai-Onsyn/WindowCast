package mai_onsyn.windowcast.core.controller

import androidx.compose.runtime.State
import androidx.compose.runtime.mutableStateOf
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.asCoroutineDispatcher
import kotlinx.coroutines.cancel
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withContext
import mai_onsyn.windowcast.core.model.ConnectionConfig
import mai_onsyn.windowcast.core.model.RemoteWindow
import mai_onsyn.windowcast.jni.RemoteControl
import mai_onsyn.windowcast.jni.WindowApplication
import java.io.File
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.Executors

/**
 * 真实控制器：通过 JNI 调用 native 的 SocketClient / GLFW 窗口。
 *
 * 所有 native 调用都串行排在单独的 `windowcast-jni` 线程上，界面线程只读写 Compose 状态，
 * 不会因为 socket 连接或窗口创建而卡住。
 */
class JniController : Controller {

    private val nativeDispatcher = Executors.newSingleThreadExecutor { runnable ->
        Thread(runnable, "windowcast-jni").apply { isDaemon = true }
    }.asCoroutineDispatcher()
    private val scope = CoroutineScope(SupervisorJob() + nativeDispatcher)

    private val _state = mutableStateOf(ConnectionState.DISCONNECTED)
    private val _errorMessage = mutableStateOf<String?>(null)
    private val _windows = mutableStateOf<List<RemoteWindow>>(emptyList())
    private val _controlledHwnds = mutableStateOf<Set<Long>>(emptySet())

    override val state: State<ConnectionState> get() = _state
    override val errorMessage: State<String?> get() = _errorMessage
    override val windows: State<List<RemoteWindow>> get() = _windows
    override val controlledHwnds: State<Set<Long>> get() = _controlledHwnds

    /** 每次连接 / 断开自增，用来丢弃过期的连接结果 */
    private var attempt = 0
    private var connectJob: Job? = null
    private var refreshJob: Job? = null
    private var connectionWatchJob: Job? = null

    /** 远程窗口 hwnd -> 本机 GLFW 画面窗口的 native 句柄 */
    private val displayHandles = ConcurrentHashMap<Long, Long>()
    private val displayWatchers = ConcurrentHashMap<Long, Job>()

    init {
        JniLibrary.ensureLoaded()
    }

    override fun connect(config: ConnectionConfig) {
        if (_state.value == ConnectionState.CONNECTING || _state.value == ConnectionState.CONNECTED) return

        val host = config.host.trim()
        if (host.isEmpty()) {
            failNow("请输入主机地址")
            return
        }
        if (config.port !in 1..65535) {
            failNow("端口需在 1~65535 之间")
            return
        }
        // 注意：当前 native 协议没有密码握手，config.password 暂不参与鉴权

        attempt++
        val current = attempt
        connectJob?.cancel()
        refreshJob?.cancel()
        connectionWatchJob?.cancel()
        _errorMessage.value = null
        _windows.value = emptyList()
        _state.value = ConnectionState.CONNECTING

        connectJob = scope.launch {
            val ok = runCatching { RemoteControl.buildConnection(host, config.port) }.getOrDefault(false)

            // 连接期间用户点了取消 / 断开：把刚建好的连接关掉
            if (current != attempt || _state.value != ConnectionState.CONNECTING) {
                if (ok) quietly { RemoteControl.closeConnection() }
                return@launch
            }
            if (!ok) {
                failNow("无法连接到 $host:${config.port}")
                return@launch
            }

            _state.value = ConnectionState.CONNECTED
            reloadWindows()
            if (current == attempt && _state.value == ConnectionState.CONNECTED) {
                startConnectionWatch(current)
            }
        }
    }

    override fun disconnect() {
        attempt++
        connectJob?.cancel()
        refreshJob?.cancel()
        connectionWatchJob?.cancel()
        _state.value = ConnectionState.DISCONNECTED
        _errorMessage.value = null
        _windows.value = emptyList()
        scope.launch { closeAllControls() }
    }

    override fun refreshWindows() {
        if (_state.value != ConnectionState.CONNECTED) return
        refreshJob?.cancel()
        refreshJob = scope.launch { reloadWindows() }
    }

    override fun launchProgram(path: String) {
        if (_state.value != ConnectionState.CONNECTED) return
        if (path.isBlank()) return
        // native 协议目前只有窗口枚举 / 采集 / 拉帧指令，没有启动远程程序的指令
        _errorMessage.value = "当前 native 接口尚未提供「启动远程程序」指令"
    }

    override fun openControl(hwnd: Long) {
        if (_state.value != ConnectionState.CONNECTED) return
        if (displayHandles.containsKey(hwnd)) return
        val window = _windows.value.firstOrNull { it.hwnd == hwnd } ?: return
        val current = attempt

        scope.launch {
            if (current != attempt || _state.value != ConnectionState.CONNECTED) return@launch
            if (displayHandles.containsKey(hwnd)) return@launch

            val casting = runCatching { WindowApplication.startWindowCast(hwnd) }.getOrDefault(false)
            if (!casting) {
                _errorMessage.value = "无法开始采集该窗口，请刷新列表后重试"
                return@launch
            }

            val handle = runCatching {
                WindowApplication.create(
                    hwnd,
                    window.title.ifBlank { "WindowCast" },
                    DEFAULT_DISPLAY_WIDTH,
                    DEFAULT_DISPLAY_HEIGHT,
                )
            }.getOrDefault(0L)
            if (handle == 0L) {
                quietly { WindowApplication.stopWindowCast(hwnd) }
                _errorMessage.value = "无法创建远程画面窗口"
                return@launch
            }

            displayHandles[hwnd] = handle
            _controlledHwnds.value = _controlledHwnds.value + hwnd
            _errorMessage.value = null
            displayWatchers[hwnd] = scope.launch { watchDisplayWindow(hwnd, handle) }
        }
    }

    override fun close() {
        attempt++
        connectJob?.cancel()
        refreshJob?.cancel()
        connectionWatchJob?.cancel()
        runBlocking {
            withContext(nativeDispatcher) { closeAllControls() }
        }
        scope.cancel()
        nativeDispatcher.close()
        _state.value = ConnectionState.DISCONNECTED
        _windows.value = emptyList()
        _errorMessage.value = null
    }

    /** 向 native 重新拉一次窗口列表（仅在已连接时有效） */
    private fun reloadWindows() {
        if (_state.value != ConnectionState.CONNECTED) return

        val json = runCatching { RemoteControl.listWindows() }.getOrDefault("")
        if (_state.value != ConnectionState.CONNECTED) return

        if (!runCatching { RemoteControl.isConnected() }.getOrDefault(false)) {
            _state.value = ConnectionState.ERROR
            _errorMessage.value = "与主机的连接已断开"
            _windows.value = emptyList()
            closeAllControls()
            return
        }
        _windows.value = runCatching { JsonReader(json).readWindows() }.getOrDefault(emptyList())
    }

    /** 每秒确认一次 socket 是否还活着，掉线就切到错误状态 */
    private fun startConnectionWatch(current: Int) {
        connectionWatchJob?.cancel()
        connectionWatchJob = scope.launch {
            while (current == attempt && _state.value == ConnectionState.CONNECTED) {
                delay(CONNECTION_WATCH_INTERVAL_MS)
                if (!runCatching { RemoteControl.isConnected() }.getOrDefault(false)) {
                    if (current == attempt && _state.value == ConnectionState.CONNECTED) {
                        _state.value = ConnectionState.ERROR
                        _errorMessage.value = "与主机的连接已断开"
                        _windows.value = emptyList()
                        closeAllControls()
                    }
                    break
                }
            }
        }
    }

    /** 监视本机画面窗口：用户点关闭按钮后回收 native 资源并更新控制中标记 */
    private suspend fun watchDisplayWindow(hwnd: Long, handle: Long) {
        try {
            while (currentCoroutineContext().isActive) {
                val open = runCatching { WindowApplication.isOpen(handle) }.getOrDefault(false)
                if (!open) break
                delay(DISPLAY_WATCH_INTERVAL_MS)
            }
        } finally {
            if (displayHandles.remove(hwnd) == handle) {
                quietly { WindowApplication.close(handle) }
                quietly { WindowApplication.stopWindowCast(hwnd) }
                displayWatchers.remove(hwnd)
                _controlledHwnds.value = _controlledHwnds.value - hwnd
            }
        }
    }

    /** 关闭所有本机画面窗口、停止共享并断开 native 连接（阻塞，需在 native 线程调用） */
    private fun closeAllControls() {
        val entries = displayHandles.entries.map { it.key to it.value }
        displayHandles.clear()
        displayWatchers.values.forEach { it.cancel() }
        displayWatchers.clear()

        entries.forEach { (hwnd, handle) ->
            quietly { WindowApplication.close(handle) }
            quietly { WindowApplication.stopWindowCast(hwnd) }
        }
        quietly { RemoteControl.closeConnection() }
        _controlledHwnds.value = emptySet()
    }

    private fun failNow(message: String) {
        _state.value = ConnectionState.ERROR
        _errorMessage.value = message
    }

    /** 清理阶段的 native 调用：失败也不影响后续清理 */
    private inline fun quietly(block: () -> Unit) {
        try {
            block()
        } catch (_: Throwable) {
        }
    }

    private companion object {
        const val DEFAULT_DISPLAY_WIDTH = 1280
        const val DEFAULT_DISPLAY_HEIGHT = 720
        const val CONNECTION_WATCH_INTERVAL_MS = 1_000L
        const val DISPLAY_WATCH_INTERVAL_MS = 300L
    }
}

/** 查找并加载 native 的 JNI 动态库（window_cast_jni.dll） */
private object JniLibrary {
    @Volatile
    private var loaded = false

    @Synchronized
    fun ensureLoaded() {
        if (loaded) return

        val candidates = buildList {
            System.getProperty("windowcast.jni.path")?.takeIf { it.isNotBlank() }?.let { add(File(it)) }
            var dir: File? = File(System.getProperty("user.dir") ?: ".").absoluteFile
            repeat(6) {
                val current = dir ?: return@repeat
                add(File(current, "native/binaries/window_cast_jni.dll"))
                dir = current.parentFile
            }
            add(File("D:/program/untitled/native/binaries/window_cast_jni.dll"))
        }
        val dll = candidates.firstOrNull { it.isFile }
            ?: throw IllegalStateException(
                "找不到 window_cast_jni.dll，请先编译 native/jni。已查找：\n" +
                    candidates.joinToString("\n") { "  " + it.path }
            )
        System.load(dll.absolutePath)
        loaded = true
    }
}

/** 解析 native `listWindows()` 返回的 JSON 数组（字段均为扁平键值） */
private class JsonReader(private val text: String) {
    private var pos = 0

    fun readWindows(): List<RemoteWindow> {
        val root = readValue() as? List<*> ?: return emptyList()
        return root.mapNotNull { item ->
            val obj = item as? Map<*, *> ?: return@mapNotNull null
            val hwnd = (obj["hwnd"] as? Number)?.toLong() ?: return@mapNotNull null
            RemoteWindow(
                hwnd = hwnd,
                title = obj["title"] as? String ?: "",
                processName = obj["processName"] as? String ?: "",
                pid = (obj["processId"] as? Number)?.toInt() ?: 0,
            )
        }
    }

    private fun skipWhitespace() {
        while (pos < text.length && text[pos].isWhitespace()) pos++
    }

    private fun peek(): Char? {
        skipWhitespace()
        return text.getOrNull(pos)
    }

    private fun expect(ch: Char) {
        skipWhitespace()
        if (text.getOrNull(pos) != ch) throw IllegalArgumentException("JSON 解析失败：位置 $pos 期望 '$ch'")
        pos++
    }

    private fun readValue(): Any? {
        skipWhitespace()
        return when (text.getOrNull(pos)) {
            null -> throw IllegalArgumentException("JSON 意外结束")
            '"' -> readString()
            '{' -> readObject()
            '[' -> readArray()
            else -> {
                val start = pos
                while (pos < text.length && text[pos] !in ",:]} \t\r\n") pos++
                when (val token = text.substring(start, pos)) {
                    "true" -> true
                    "false" -> false
                    "null" -> null
                    else -> token.toLongOrNull() ?: token.toDoubleOrNull()
                        ?: throw IllegalArgumentException("JSON 非法数值：$token")
                }
            }
        }
    }

    private fun readString(): String {
        skipWhitespace()
        if (text.getOrNull(pos) != '"') throw IllegalArgumentException("JSON 期望字符串")
        pos++
        val sb = StringBuilder()
        while (pos < text.length) {
            when (val c = text[pos++]) {
                '"' -> return sb.toString()
                '\\' -> {
                    if (pos >= text.length) break
                    when (val esc = text[pos++]) {
                        '"' -> sb.append('"')
                        '\\' -> sb.append('\\')
                        '/' -> sb.append('/')
                        'b' -> sb.append('\b')
                        'f' -> sb.append('\u000C')
                        'n' -> sb.append('\n')
                        'r' -> sb.append('\r')
                        't' -> sb.append('\t')
                        'u' -> {
                            if (pos + 4 > text.length) throw IllegalArgumentException("JSON 非法 unicode 转义")
                            sb.append(text.substring(pos, pos + 4).toInt(16).toChar())
                            pos += 4
                        }
                        else -> sb.append(esc)
                    }
                }
                else -> sb.append(c)
            }
        }
        throw IllegalArgumentException("JSON 字符串未闭合")
    }

    private fun readObject(): Map<String, Any?> {
        expect('{')
        val map = LinkedHashMap<String, Any?>()
        skipWhitespace()
        if (peek() == '}') {
            pos++
            return map
        }
        while (true) {
            val key = readString()
            expect(':')
            map[key] = readValue()
            when (peek()) {
                ',' -> pos++
                '}' -> {
                    pos++
                    return map
                }
                else -> throw IllegalArgumentException("JSON 对象格式错误")
            }
        }
    }

    private fun readArray(): List<Any?> {
        expect('[')
        val list = ArrayList<Any?>()
        skipWhitespace()
        if (peek() == ']') {
            pos++
            return list
        }
        while (true) {
            list += readValue()
            when (peek()) {
                ',' -> pos++
                ']' -> {
                    pos++
                    return list
                }
                else -> throw IllegalArgumentException("JSON 数组格式错误")
            }
        }
    }
}
