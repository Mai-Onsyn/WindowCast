package mai_onsyn.windowcast

import androidx.compose.ui.window.Window
import androidx.compose.ui.window.application

fun main() = application {
    Window(
        onCloseRequest = ::exitApplication,
        title = "WindowCast",
    ) {
        App()
    }
}
