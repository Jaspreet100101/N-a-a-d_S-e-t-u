package com.naadsetu.android

internal object AudioEngine {
    init { System.loadLibrary("naad_setu") }
    external fun nativeStart(mode: Int, host: String, code: String): Int
    external fun nativeStop()
    external fun nativeStats(): LongArray
    external fun nativeErrorText(code: Int): String
}

internal data class StreamInfo(val rate: Long, val channels: Long, val burst: Long, val buffer: Long, val api: Long) {
    fun describe(): String = if (rate == 0L) "Inactive" else
        "$rate Hz • $channels ch • ${when (api) { 1L -> "OpenSL ES"; 2L -> "AAudio"; else -> "API $api" }}\nBurst: $burst frames • Buffer: $buffer frames"
}
internal data class AudioStats(val mode: Int, val error: Int, val outFrames: Long, val inFrames: Long, val peak: Int, val speaker: StreamInfo, val microphone: StreamInfo, val network: Int, val sent: Long, val received: Long, val lost: Long, val underruns: Long) {
    companion object {
        fun read(): AudioStats {
            val a = AudioEngine.nativeStats()
            fun info(i: Int) = StreamInfo(a[i], a[i+1], a[i+2], a[i+3], a[i+4])
            return AudioStats(a[0].toInt(), a[1].toInt(), a[2], a[3], a[4].toInt(), info(5), info(10), a[15].toInt(), a[16], a[17], a[18], a[19])
        }
    }
}
