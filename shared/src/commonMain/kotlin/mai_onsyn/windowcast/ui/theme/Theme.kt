package mai_onsyn.windowcast.ui.theme

import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable

/**
 * 全局主题。
 *
 * **项目约定（勿破例）**：直接使用 Compose / Material3 的默认配色、字形与形状，
 * 不自定义 `colorScheme` / `typography` / `shapes`。
 *
 * 需要区分层级时取默认主题的语义色：页面底色用 `background`，
 * 列表容器用 `surfaceContainer`，次要文字用 `onSurfaceVariant`，
 * 选中态用 `secondaryContainer`，失败用 `error`，成功用 `tertiary`。
 */
@Composable
fun AppTheme(content: @Composable () -> Unit) {
    MaterialTheme(content = content)
}
