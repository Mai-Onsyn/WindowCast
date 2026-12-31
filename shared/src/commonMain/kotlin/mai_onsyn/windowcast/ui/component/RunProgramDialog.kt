package mai_onsyn.windowcast.ui.component

/*
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog

/** 弹窗宽度：够放下一条完整路径，比 Material 默认的 AlertDialog 窄一圈 */
private val DialogWidth = 300.dp


@Composable
internal fun RunProgramDialog(
    path: String,
    onPathChange: (String) -> Unit,
    onDismiss: () -> Unit,
    onConfirm: () -> Unit,
) {
    Dialog(onDismissRequest = onDismiss) {          //弹窗容器
        Surface(
            shape = RoundedCornerShape(10.dp),
            color = MaterialTheme.colorScheme.surfaceContainerHigh,
            tonalElevation = 4.dp,
        ) {
            Column(                                 //弹窗底板
                modifier = Modifier
                    .width(DialogWidth)
                    .padding(16.dp),
            ) {
                Text("运行程序", style = MaterialTheme.typography.titleSmall)
                Spacer(Modifier.height(10.dp))
                CompactTextField(
                    value = path,
                    onValueChange = onPathChange,
                    placeholder = "C:\\Windows\\System32\\notepad.exe",
                    modifier = Modifier.fillMaxWidth(),
                )
                Spacer(Modifier.height(10.dp))
                Row(                    //按钮行
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(4.dp, Alignment.End),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    TextButton(
                        onClick = onDismiss,
                        contentPadding = PaddingValues(horizontal = 10.dp),
                        modifier = Modifier.height(30.dp),
                    ) { Text("取消") }
                    Button(
                        onClick = onConfirm,
                        enabled = path.isNotBlank(),
                        contentPadding = PaddingValues(horizontal = 14.dp),
                        modifier = Modifier.height(30.dp),
                    ) { Text("运行") }
                }
            }
        }
    }
}
*/
