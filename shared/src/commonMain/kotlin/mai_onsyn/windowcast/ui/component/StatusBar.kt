package mai_onsyn.windowcast.ui.component

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import mai_onsyn.windowcast.core.controller.ConnectionState
import mai_onsyn.windowcast.ui.state.AppState


@Composable
internal fun StatusBar(state: AppState, modifier: Modifier = Modifier) {
    val error = state.errorMessage
    val text = when {
        error != null -> error
        state.connectionState == ConnectionState.CONNECTED -> "已连接"
        state.connectionState == ConnectionState.CONNECTING -> "正在连接…"
        else -> "未连接"
    }
    val textColor = if (error != null) {            //颜色
        MaterialTheme.colorScheme.error
    } else {
        MaterialTheme.colorScheme.onSurfaceVariant
    }

    Column(modifier.fillMaxWidth()) {
        HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)//分割线
        Row(
            modifier = Modifier.fillMaxWidth().padding(horizontal = 12.dp, vertical = 5.dp),
            verticalAlignment = Alignment.CenterVertically,//垂直居中对齐
        ) {
            Text(
                text = text,
                style = MaterialTheme.typography.bodySmall,
                color = textColor,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,//：只显示一行，超长用省略号截断，
                modifier = Modifier.weight(1f),//占满剩余空间
            )
            if (state.connected) {          //窗口数量统计
                Spacer(Modifier.width(12.dp))
                val controlled = state.controlledHwnds.size     //正在被控制的窗口数
                val summary = if (controlled > 0) {
                    "${state.windows.size} 个窗口 · $controlled 个控制中"
                } else {
                    "${state.windows.size} 个窗口"
                }
                Text(
                    text = summary,
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }
    }
}
