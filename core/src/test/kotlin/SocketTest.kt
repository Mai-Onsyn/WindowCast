import mai_onsyn.windowcast.jni.TestConnection
import kotlin.test.Test

class SocketTest {
    @Test
    fun testSocket() {
        System.loadLibrary("../native/binaries/window_cast_jni")

        val con = TestConnection()
        con.test()
    }
}