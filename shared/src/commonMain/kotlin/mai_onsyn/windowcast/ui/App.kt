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
//import mai_onsyn.windowcast.ui.component.RunProgramDialog
import mai_onsyn.windowcast.ui.component.StatusBar
import mai_onsyn.windowcast.ui.component.WindowTable
import mai_onsyn.windowcast.ui.state.AppState
import mai_onsyn.windowcast.ui.theme.AppTheme


@Composable
fun App(controller: Controller = remember { FakeController() }) {
    DisposableEffect(controller) { onDispose { controller.close() } }// 控制器生命周期：离开界面时关闭
    val state = remember(controller) { AppState(controller) }       //实例化AppState

    // 窗口列表刷新后清掉指向已消失窗口的选中项
    val windows = state.windows
    LaunchedEffect(windows) { state.syncSelection() }//启动一个协程

    AppTheme {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .background(MaterialTheme.colorScheme.background),
        ) {
            WindowsPage(state, Modifier.weight(1f).fillMaxWidth())      //主体页面
            StatusBar(state)                                            //底部状态条
        }

//        if (state.showRunDialog) {                                  //弹窗
//            RunProgramDialog(
//                path = state.runPath,
//                onPathChange = { state.runPath = it },
//                onDismiss = { state.showRunDialog = false },
//                onConfirm = state::confirmRunProgram,
//            )
//        }
    }
}

@Composable
private fun WindowsPage(state: AppState, modifier: Modifier = Modifier) {
    Column(modifier) {
        // 标题栏：页面名 + 连接状态 + 操作按钮
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(start = 12.dp, end = 12.dp, top = 10.dp, bottom = 2.dp),
            horizontalArrangement = Arrangement.spacedBy(6.dp),//子元素之间统一间隔 6dp。
            verticalAlignment = Alignment.CenterVertically,//子元素垂直居中对齐。
        ) {
            Text("远程窗口", style = MaterialTheme.typography.titleMedium)
            Spacer(Modifier.width(2.dp))
            ConnectionBadge(state.connectionState)
            Spacer(Modifier.weight(1f))

            TextButton(
                onClick = state::refresh,//点击时调用 AppState.refresh()，
                enabled = state.connected,//只有已连接时才能刷新
                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp),
            ) { Text("刷新") }
//            OutlinedButton(
//                onClick = state::openRunDialog,
//                enabled = state.connected,
//                shape = MaterialTheme.shapes.medium,
//                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp),
//            ) { Text("运行程序…") }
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
