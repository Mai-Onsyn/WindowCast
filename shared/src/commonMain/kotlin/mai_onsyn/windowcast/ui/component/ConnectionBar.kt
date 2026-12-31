package mai_onsyn.windowcast.ui.component

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.width
import androidx.compose.material3.Button
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import mai_onsyn.windowcast.ui.state.AppState


@Composable
internal fun ConnectionBar(state: AppState, modifier: Modifier = Modifier) {
    val editable = !state.busy    //忙碌时（正在连接/断开中）整行输入框都禁用。
    Row(
        modifier = modifier.fillMaxWidth(),     //整条占满宽度。
        horizontalArrangement = Arrangement.spacedBy(6.dp), //子项之间统一 6dp
        verticalAlignment = Alignment.CenterVertically,         //输入框和按钮垂直居中。
    ) {
        CompactTextField(
            value = state.host,
            onValueChange = { state.host = it },
            placeholder = "主机",
            enabled = editable,             //忙碌时禁用。
            modifier = Modifier.width(140.dp),
        )
        CompactTextField(
            value = state.portText,
            onValueChange = state::onPortChange,
            placeholder = "端口",
            enabled = editable,
            modifier = Modifier.width(56.dp),
        )
//        CompactTextField(
//            value = state.password,
//            onValueChange = { state.password = it },
//            placeholder = "密码",
//            enabled = editable,
//            password = true,
//            modifier = Modifier.width(104.dp),
//        )
        when {
            state.connected -> TextButton(
                onClick = state::disconnect,
                contentPadding = PaddingValues(horizontal = 14.dp, vertical = 6.dp),
            ) { Text("断开") }

            state.connecting -> OutlinedButton(
                onClick = state::disconnect,
                contentPadding = PaddingValues(horizontal = 14.dp, vertical = 6.dp),
            ) { Text("取消") }

            else -> Button(
                onClick = state::connect,
                contentPadding = PaddingValues(horizontal = 14.dp, vertical = 6.dp),
            ) { Text("连接") }
        }
    }
}
