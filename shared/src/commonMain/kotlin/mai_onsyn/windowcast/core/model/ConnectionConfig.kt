package mai_onsyn.windowcast.core.model

/** 连接被控端所需的参数（由界面表单填写，合法性由 Controller 校验） */
data class ConnectionConfig(
    val host: String = DEFAULT_HOST,
    val port: Int = DEFAULT_PORT,
    val password: String = "",
) {
    companion object {
        const val DEFAULT_HOST: String = "127.0.0.1"
        const val DEFAULT_PORT: Int = 36676
    }
}
