package mai_onsyn.windowcast.ui.component

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import mai_onsyn.windowcast.core.model.RemoteWindow

// 各列宽度（表头与数据行共用，保证对齐）
private val ProcessColumnWidth = 120.dp
private val PidColumnWidth = 56.dp
private val HwndColumnWidth = 100.dp
private const val ROW_HORIZONTAL_PADDING = 12

/**
 * 远程窗口表（任务管理器「进程」页的样式）。
 *
 * 唯一使用容器色的地方：小圆角 [Surface]（`surfaceContainer`），
 * 表头 + 分隔线 + 可滚动的行列表。单击选中，选中行用 `secondaryContainer` 整行高亮；
 * 已打开远程控制的窗口用 `tertiaryContainer` 整行高亮并带「控制中」标记，与选中态区分。
 */
@Composable
internal fun WindowTable(
    windows: List<RemoteWindow>,
    selectedHwnd: Long?,
    controlledHwnds: Set<Long>,
    connected: Boolean,
    onSelect: (Long) -> Unit,
    modifier: Modifier = Modifier,
) {
    Surface(
        modifier = modifier,
        shape = RoundedCornerShape(8.dp),           //8dp 圆角。
        color = MaterialTheme.colorScheme.surfaceContainer,
    ) {
        Column(Modifier.fillMaxSize()) {            //占满区域
            TableHeader()                           //表头
            HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)//分割线

            if (windows.isEmpty()) {
                Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
                    Text(
                        if (connected) "没有可控制的窗口" else "未连接主机",
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            } else {
                LazyColumn(Modifier.fillMaxSize()) {            //懒加载纵向列表，
                    items(windows, key = { it.hwnd }) { window ->
                        WindowRow(
                            window = window,
                            selected = window.hwnd == selectedHwnd,
                            controlled = window.hwnd in controlledHwnds,
                            onClick = { onSelect(window.hwnd) },
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun TableHeader() {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .height(30.dp)
            .padding(horizontal = ROW_HORIZONTAL_PADDING.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        HeaderCell("窗口", Modifier.weight(1f))
        HeaderCell("进程", Modifier.width(ProcessColumnWidth))
        HeaderCell("PID", Modifier.width(PidColumnWidth), TextAlign.End)
        HeaderCell("句柄", Modifier.width(HwndColumnWidth))
    }
}

@Composable
private fun HeaderCell(
    text: String,
    modifier: Modifier,
    textAlign: TextAlign = TextAlign.Start,
) {
    Text(
        text = text,
        style = MaterialTheme.typography.labelSmall,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
        textAlign = textAlign,
        maxLines = 1,
        modifier = modifier,
    )
}

@Composable
private fun WindowRow(
    window: RemoteWindow,
    selected: Boolean,
    controlled: Boolean,
    onClick: () -> Unit,
) {
    val colors = MaterialTheme.colorScheme
    // 控制中优先于选中：已经拉起远程控制的窗口始终保持成功色，方便一眼确认
    val background = when {
        controlled -> colors.tertiaryContainer
        selected -> colors.secondaryContainer
        else -> Color.Transparent
    }
    val primaryText = when {
        controlled -> colors.onTertiaryContainer
        selected -> colors.onSecondaryContainer
        else -> colors.onSurface
    }
    val secondaryText = when {
        controlled -> colors.onTertiaryContainer
        selected -> colors.onSecondaryContainer
        else -> colors.onSurfaceVariant
    }

    Row(
        modifier = Modifier
            .fillMaxWidth()
            .height(32.dp)
            .background(background)
            .clickable(onClick = onClick)
            .padding(horizontal = ROW_HORIZONTAL_PADDING.dp),
        verticalAlignment = Alignment.CenterVertically,  //四个单元格垂直居中。
    ) {
        Row(
            modifier = Modifier.weight(1f),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                text = window.title.ifBlank { "（无标题）" },        //标题
                style = MaterialTheme.typography.bodySmall,
                color = primaryText,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f, fill = false),
            )
            if (controlled) {
                Spacer(Modifier.width(8.dp))
                Text(
                    text = "控制中",                               //控制中标记
                    style = MaterialTheme.typography.labelSmall,
                    color = colors.tertiary,
                    maxLines = 1,
                )
            }
        }
        Text(                               //进程名
            text = window.processName,
            style = MaterialTheme.typography.bodySmall,
            color = secondaryText,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.width(ProcessColumnWidth),
        )
        Text(                               //PID
            text = window.pid.toString(),
            style = MaterialTheme.typography.bodySmall,
            color = secondaryText,
            textAlign = TextAlign.End,
            maxLines = 1,
            modifier = Modifier.width(PidColumnWidth),
        )
        Text(                               //句柄
            text = window.hwndText,
            style = MaterialTheme.typography.bodySmall,
            color = secondaryText,
            fontFamily = FontFamily.Monospace,
            maxLines = 1,
            modifier = Modifier.width(HwndColumnWidth),
        )
    }
}
