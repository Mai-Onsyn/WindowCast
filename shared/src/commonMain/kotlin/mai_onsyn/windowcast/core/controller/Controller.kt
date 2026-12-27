package mai_onsyn.windowcast.core.controller

import androidx.compose.runtime.State
import mai_onsyn.windowcast.core.model.ConnectionConfig
import mai_onsyn.windowcast.core.model.RemoteWindow

/** 连接状态 */
enum class ConnectionState {
    /** 未连接 */
    DISCONNECTED,

    /** 连接 / 握手中 */
    CONNECTING,

    /** 已连接 */
    CONNECTED,

    /** 出错（具体原因见 [Controller.errorMessage]） */
    ERROR,
}

/**
 * 控制台与底层（native / JNI）之间的唯一接口。
 *
 * 状态通过 Compose 的 [State] 暴露，界面读取后自动重组；
 * 实现方负责在后台线程更新状态，界面代码不感知线程模型。
 *
 * 所有方法都应立即返回：连接、枚举窗口、拉起程序等耗时操作由实现方放到后台执行，
 * 结果通过状态变更反馈。
 */
interface Controller {

    val state: State<ConnectionState>

    /** 最近一次失败的原因（中文，给界面直接展示）；成功连接或断开后清空 */
    val errorMessage: State<String?>

    /** 远程主机当前可控制的顶层窗口列表，每次连接 / 刷新时由 native 枚举 */
    val windows: State<List<RemoteWindow>>

    /** 当前已打开远程控制（本机画面窗口）的远程窗口句柄集合 */
    val controlledHwnds: State<Set<Long>>

    /** 连接远程主机并完成握手鉴权 */
    fun connect(config: ConnectionConfig)

    /** 主动断开连接，回到 [ConnectionState.DISCONNECTED]，清空窗口列表 */
    fun disconnect()

    /** 重新向远程主机枚举窗口列表（连接中调用有效） */
    fun refreshWindows()

    /** 让远程主机启动指定路径的程序；启动出的窗口会出现在后续的窗口列表里 */
    fun launchProgram(path: String)

    /**
     * 打开远程控制：由 native 侧在本机拉起独立的 GLFW 窗口负责画面渲染与键鼠注入，
     * Compose 侧只发指令，不参与任何渲染。
     */
    fun openControl(hwnd: Long)

    /** 释放底层资源（退出程序时调用），默认无操作 */
    fun close() {}
}
