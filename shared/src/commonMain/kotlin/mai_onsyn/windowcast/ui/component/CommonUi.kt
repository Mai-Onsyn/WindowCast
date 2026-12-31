package mai_onsyn.windowcast.ui.component

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.unit.dp
import mai_onsyn.windowcast.core.controller.ConnectionState

/** 紧凑输入框高度（Material3 默认 OutlinedTextField 最小 56dp，对任务管理器式布局太占地方） */
private val CompactFieldHeight = 32.dp

@Suppress("DEPRECATION")
@Composable
internal fun CompactTextField(                  //输入框
    value: String,
    onValueChange: (String) -> Unit,
    placeholder: String,
    modifier: Modifier = Modifier,  //布局修饰符
    enabled: Boolean = true,
    password: Boolean = false,
) {
    val colors = MaterialTheme.colorScheme              //定义颜色
    var focused by remember { mutableStateOf(false) }//表示输入框当前是否获得焦点
    val borderColor = when {
        !enabled -> colors.outlineVariant.copy(alpha = 0.5f)        //根据焦点/可用性算颜色
        focused -> colors.primary
        else -> colors.outlineVariant
    }
    val textColor = if (enabled) colors.onSurface else colors.onSurfaceVariant.copy(alpha = 0.6f)

    BasicTextField(
        value = value,                  //受控值与回调
        onValueChange = onValueChange,
        enabled = enabled,              //可用性与单行
        singleLine = true,
        textStyle = MaterialTheme.typography.bodySmall.copy(color = textColor),//文本样式与光标
        cursorBrush = SolidColor(colors.primary),//光标模式
        visualTransformation = if (password) PasswordVisualTransformation() else VisualTransformation.None,//密码模式加密
        modifier = modifier.onFocusChanged { focused = it.isFocused },                      //焦点监听
        decorationBox = { innerTextField ->             //画外壳
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(CompactFieldHeight)
                    .background(colors.background, RoundedCornerShape(6.dp))
                    .border(1.dp, borderColor, RoundedCornerShape(6.dp))
                    .padding(horizontal = 10.dp),
                contentAlignment = Alignment.CenterStart,       //垂直居中.水平靠左
            ) {
                if (value.isEmpty()) {
                    Text(
                        text = placeholder,
                        style = MaterialTheme.typography.bodySmall,
                        color = colors.onSurfaceVariant.copy(alpha = 0.7f),
                        maxLines = 1,
                    )
                }
                innerTextField()
            }
        },
    )
}


@Composable
internal fun ConnectionBadge(state: ConnectionState, modifier: Modifier = Modifier) {
    val label: String
    val color = when (state) {
        ConnectionState.DISCONNECTED -> {
            label = "未连接"
            MaterialTheme.colorScheme.onSurfaceVariant
        }

        ConnectionState.CONNECTING -> {
            label = "连接中"
            MaterialTheme.colorScheme.primary
        }

        ConnectionState.CONNECTED -> {
            label = "已连接"
            MaterialTheme.colorScheme.tertiary
        }

        ConnectionState.ERROR -> {
            label = "连接失败"
            MaterialTheme.colorScheme.error
        }
    }
    Row(modifier = modifier, verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(7.dp).background(color, CircleShape))//圆点
        Spacer(Modifier.width(6.dp))//间隔 6dp
        Text(label, style = MaterialTheme.typography.labelMedium, color = color)
    }
}
