package mai_onsyn.windowcast

interface Platform {
    val name: String
}

expect fun getPlatform(): Platform
