package mai_onsyn.windowcast.ui.state

import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import mai_onsyn.windowcast.core.controller.ConnectionState
import mai_onsyn.windowcast.core.controller.Controller
import mai_onsyn.windowcast.core.model.ConnectionConfig
import mai_onsyn.windowcast.core.model.RemoteWindow

/**
 * 控制台的全部界面状态（把状态从 Composable 里搬出来，界面文件只负责摆放与接线）。
 *
 * 控制器状态（连接状态、错误信息、窗口列表）直接透传自 [Controller]；
 * 表单、选中项、已打开远程控制的窗口与弹窗开关属于纯界面状态，只存在这里。
 */
@Stable
class AppState(private val controller: Controller) {

    // ==================== 连接表单 ====================

    var host by mutableStateOf(ConnectionConfig.DEFAULT_HOST)
    var portText by mutableStateOf(ConnectionConfig.DEFAULT_PORT.toString())
    var password by mutableStateOf("")

    // ==================== 选择 / 远程控制 / 弹窗 ====================

    /** 当前选中的远程窗口句柄；`null` 表示未选中 */
    var selectedHwnd by mutableStateOf<Long?>(null)

    var showRunDialog by mutableStateOf(false)
    var runPath by mutableStateOf("")

    // ==================== 控制器状态 ====================

    val connectionState: ConnectionState get() = controller.state.value
    val errorMessage: String? get() = controller.errorMessage.value
    val windows: List<RemoteWindow> get() = controller.windows.value

    /** 已打开远程控制的窗口句柄集合（由控制器维护，窗口表据此标出「控制中」） */
    val controlledHwnds: Set<Long> get() = controller.controlledHwnds.value

    // ==================== 派生 ====================

    val connected: Boolean get() = connectionState == ConnectionState.CONNECTED
    val connecting: Boolean get() = connectionState == ConnectionState.CONNECTING

    /** 连接中或已连接：表单锁定，连接按钮变为断开 / 取消 */
    val busy: Boolean get() = connecting || connected

    val selectedWindow: RemoteWindow? get() = windows.firstOrNull { it.hwnd == selectedHwnd }

    val canOpenControl: Boolean get() = connected && selectedWindow != null

    // ==================== 动作 ====================

    /** 端口输入：只留数字，最多 5 位 */
    fun onPortChange(value: String) {
        portText = value.filter(Char::isDigit).take(5)
    }

    fun connect() {
        controller.connect(ConnectionConfig(host.trim(), portText.toIntOrNull() ?: -1, password))
    }

    fun disconnect() {
        controller.disconnect()
        selectedHwnd = null
    }

    fun refresh() {
        controller.refreshWindows()
    }

    fun openRunDialog() {
        runPath = ""
        showRunDialog = true
    }

    fun confirmRunProgram() {
        val path = runPath.trim()
        if (path.isEmpty()) return
        controller.launchProgram(path)
        showRunDialog = false
    }

    /** 对选中窗口发起远程控制（由控制器打开原生画面窗口并更新 [controlledHwnds]） */
    fun openControl() {
        val window = selectedWindow ?: return
        controller.openControl(window.hwnd)
    }

    /** 窗口列表刷新后，清掉指向已消失窗口的选中项 */
    fun syncSelection() {
        val existing = windows.mapTo(HashSet()) { it.hwnd }
        if (selectedHwnd != null && selectedHwnd !in existing) {
            selectedHwnd = null
        }
    }
}
