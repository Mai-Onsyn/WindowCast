package mai_onsyn.windowcast

import androidx.compose.runtime.remember
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Window
import androidx.compose.ui.window.application
import androidx.compose.ui.window.rememberWindowState
import mai_onsyn.windowcast.core.controller.JniController
import mai_onsyn.windowcast.ui.App

/**
 * 桌面端入口 —— **只做平台配置**。
 *
 * 业务逻辑、界面与状态全部在 `shared` 模块（`mai_onsyn.windowcast.*`），
 * 这里只负责窗口宿主，并把真实 JNI 控制器注入界面。
 */
fun main() = application {
    Window(
        onCloseRequest = ::exitApplication,
        title = "WindowCast 控制台",
        state = rememberWindowState(width = 860.dp, height = 500.dp),
    ) {
        val controller = remember { JniController() }
        App(controller)
    }
}
