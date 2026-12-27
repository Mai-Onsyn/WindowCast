package mai_onsyn.windowcast.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import mai_onsyn.windowcast.core.controller.Controller
import mai_onsyn.windowcast.core.controller.FakeController
import mai_onsyn.windowcast.ui.component.ConnectionBadge
import mai_onsyn.windowcast.ui.component.ConnectionBar
import mai_onsyn.windowcast.ui.component.RunProgramDialog
import mai_onsyn.windowcast.ui.component.StatusBar
import mai_onsyn.windowcast.ui.component.WindowTable
import mai_onsyn.windowcast.ui.state.AppState
import mai_onsyn.windowcast.ui.theme.AppTheme

/**
 * 应用根 Composable。
 *
 * 单页布局，纵向结构：标题栏（页面名 + 连接状态 + 操作按钮）→ 连接栏 → 窗口表 → 底部状态条。
 * 画面渲染与键鼠控制由 native 侧拉起的 GLFW 窗口负责，Compose 这边只做管理界面，不渲染任何画面。
 *
 * @param controller 底层控制器；由 desktopApp 注入真实 JNI 实现，默认使用 [FakeController] 占位
 */
@Composable
fun App(controller: Controller = remember { FakeController() }) {
    DisposableEffect(controller) { onDispose { controller.close() } }//生命周期：关闭控制器
    val state = remember(controller) { AppState(controller) }       //实例化AppState

    // 窗口列表刷新后清掉指向已消失窗口的选中项
    val windows = state.windows
    LaunchedEffect(windows) { state.syncSelection() }

    AppTheme {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .background(MaterialTheme.colorScheme.background),
        ) {
            WindowsPage(state, Modifier.weight(1f).fillMaxWidth())      //主体页面
            StatusBar(state)                                            //底部状态条
        }

        if (state.showRunDialog) {                                  //弹窗
            RunProgramDialog(
                path = state.runPath,
                onPathChange = { state.runPath = it },
                onDismiss = { state.showRunDialog = false },
                onConfirm = state::confirmRunProgram,
            )
        }
    }
}

/**
 * 「远程窗口」主页面。
 *
 * 操作按钮收到标题栏右侧，与页面名、连接状态同一行；连接表单单独占一行。
 * 只有窗口表使用 `surfaceContainer` 容器，其余直接铺在页面底色上。
 */
@Composable
private fun WindowsPage(state: AppState, modifier: Modifier = Modifier) {
    Column(modifier) {
        // 标题栏：页面名 + 连接状态 + 操作按钮
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(start = 12.dp, end = 12.dp, top = 10.dp, bottom = 2.dp),
            horizontalArrangement = Arrangement.spacedBy(6.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text("远程窗口", style = MaterialTheme.typography.titleMedium)
            Spacer(Modifier.width(2.dp))
            ConnectionBadge(state.connectionState)
            Spacer(Modifier.weight(1f))

            TextButton(
                onClick = state::refresh,
                enabled = state.connected,
                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp),
            ) { Text("刷新") }
            OutlinedButton(
                onClick = state::openRunDialog,
                enabled = state.connected,
                shape = MaterialTheme.shapes.medium,
                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp),
            ) { Text("运行程序…") }
            Button(
                onClick = state::openControl,
                enabled = state.canOpenControl,
                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp),
            ) { Text("远程控制") }
        }

        // 连接栏
        ConnectionBar(
            state = state,
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 4.dp),
        )

        // 错误提示（校验失败 / 握手失败等）
        val error = state.errorMessage
        if (error != null) {
            Text(
                text = error,
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.error,
                modifier = Modifier.padding(start = 12.dp, end = 12.dp, top = 2.dp),
            )
        }

        Spacer(Modifier.height(4.dp))

        // 窗口表
        WindowTable(
            windows = state.windows,
            selectedHwnd = state.selectedHwnd,
            controlledHwnds = state.controlledHwnds,
            connected = state.connected,
            onSelect = { state.selectedHwnd = it },
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth()
                .padding(start = 12.dp, end = 12.dp, bottom = 8.dp),
        )
    }
}
