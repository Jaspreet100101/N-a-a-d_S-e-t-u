package com.naadsetu.android

import android.Manifest
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.content.pm.PackageManager
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.SystemClock


class AudioService : Service() {

    companion object {

        const val EXTRA_MODE = "mode"
        const val EXTRA_HOST = "host"
        const val EXTRA_CODE = "code"

        const val ACTION_START =
            "com.naadsetu.android.START"

        const val ACTION_STOP =
            "com.naadsetu.android.STOP"

        private const val CHANNEL = "naad_audio"
        private const val ID = 10

        private const val CONNECTION_TIMEOUT = 12000L

        @Volatile
        internal var stats: AudioStats? = null
            private set

        @Volatile
        internal var status: String = "Disconnected"
            private set
    }

    private val handler = Handler(
        Looper.getMainLooper()
    )

    private var connectionStarted = 0L

    private var everConnected = false


    // ========================================================
    // Monitor connection
    // ========================================================

    private val poll = object : Runnable {

        override fun run() {

            val next = AudioStats.read()

            stats = next

            if (next.error != 0) {

                status = "Audio stopped: " +
                        AudioEngine.nativeErrorText(next.error)

                stopSelf()

                return
            }

            if (next.mode == 0) {

                status = "Audio stopped"

                stopSelf()

                return
            }

            when (next.network) {

                2 -> {

                    everConnected = true

                    status = "Connected"
                }

                1 -> {

                    status = if (everConnected) {

                        "Reconnecting..."

                    } else {

                        "Connecting to Arch Linux..."
                    }

                    val elapsed =
                        SystemClock.elapsedRealtime() -
                                connectionStarted

                    if (!everConnected &&
                        elapsed >= CONNECTION_TIMEOUT) {

                        status =
                            "Connection failed. Check password and network."

                        stopSelf()

                        return
                    }
                }
            }

            handler.postDelayed(this, 500)
        }
    }


    // ========================================================
    // Service initialization
    // ========================================================

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {

        super.onCreate()

        getSystemService(
            NotificationManager::class.java
        ).createNotificationChannel(

            NotificationChannel(
                CHANNEL,
                "Wireless audio",
                NotificationManager.IMPORTANCE_LOW
            )
        )
    }


    // ========================================================
    // Start audio
    // ========================================================

    override fun onStartCommand(
        intent: Intent?,
        flags: Int,
        startId: Int
    ): Int {

        if (intent?.action == ACTION_STOP) {

            status = "Disconnected"

            stopSelf()

            return START_NOT_STICKY
        }

        if (intent?.action != ACTION_START) {

            stopSelf()

            return START_NOT_STICKY
        }

        val mode = intent.getIntExtra(
            EXTRA_MODE,
            0
        )

        val host = intent.getStringExtra(
            EXTRA_HOST
        ).orEmpty()

        val code = intent.getStringExtra(
            EXTRA_CODE
        ).orEmpty()

        // Local diagnostic mode is no longer available
        // through the Android service.
        if (mode !in 1..3 ||
            host.isEmpty() ||
            !code.matches(Regex("[0-9a-fA-F]{16}"))) {

            status = "Invalid connection settings"

            stopSelf()

            return START_NOT_STICKY
        }

        if ((mode and 2) != 0 &&
            checkSelfPermission(
                Manifest.permission.RECORD_AUDIO
            ) != PackageManager.PERMISSION_GRANTED) {

            status = "Microphone permission required"

            stopSelf()

            return START_NOT_STICKY
        }

        handler.removeCallbacks(poll)

        AudioEngine.nativeStop()

        stats = null

        everConnected = false

        status = "Connecting to Arch Linux..."

        try {

            val notification = notification(mode)

            if (Build.VERSION.SDK_INT >= 29) {

                var type = 0

                if ((mode and 1) != 0) {

                    type = type or
                            ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK
                }

                if ((mode and 2) != 0 &&
                    Build.VERSION.SDK_INT >= 30) {

                    type = type or
                            ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE
                }

                startForeground(
                    ID,
                    notification,
                    type
                )

            } else {

                startForeground(
                    ID,
                    notification
                )
            }

            val result = AudioEngine.nativeStart(
                mode,
                host,
                code
            )

            if (result != 0) {

                status = "Audio start failed: " +
                        AudioEngine.nativeErrorText(result)

                stopSelf()

            } else {

                connectionStarted =
                    SystemClock.elapsedRealtime()

                handler.post(poll)
            }

        } catch (e: Exception) {

            status = "Could not start audio: ${e.message}"

            stopSelf()
        }

        return START_NOT_STICKY
    }


    // ========================================================
    // Foreground notification
    // ========================================================

    private fun notification(mode: Int): Notification {

        val open = PendingIntent.getActivity(
            this,
            0,
            Intent(this, MainActivity::class.java),
            PendingIntent.FLAG_IMMUTABLE or
                    PendingIntent.FLAG_UPDATE_CURRENT
        )

        val stop = PendingIntent.getService(
            this,
            1,
            Intent(
                this,
                AudioService::class.java
            ).setAction(ACTION_STOP),

            PendingIntent.FLAG_IMMUTABLE or
                    PendingIntent.FLAG_UPDATE_CURRENT
        )

        val description = when (mode) {

            1 -> "Wireless speaker active"

            2 -> "Wireless microphone active"

            else -> "Wireless speaker and microphone active"
        }

        return Notification.Builder(this, CHANNEL)

            .setSmallIcon(R.drawable.ic_notification)

            .setContentTitle("Naad Setu")

            .setContentText(description)

            .setContentIntent(open)

            .setOngoing(true)

            .setOnlyAlertOnce(true)

            .addAction(

                Notification.Action.Builder(
                    null,
                    "Disconnect",
                    stop
                ).build()
            )

            .build()
    }


    // ========================================================
    // Stop audio
    // ========================================================

    override fun onDestroy() {

        handler.removeCallbacks(poll)

        AudioEngine.nativeStop()

        stats = null

        if (status == "Connected" ||
            status.startsWith("Connecting") ||
            status.startsWith("Reconnecting")) {

            status = "Disconnected"
        }

        stopForeground(STOP_FOREGROUND_REMOVE)

        super.onDestroy()
    }
}





//package com.naadsetu.android
//
//import android.Manifest
//import android.app.Notification
//import android.app.NotificationChannel
//import android.app.NotificationManager
//import android.app.PendingIntent
//import android.app.Service
//import android.content.Intent
//import android.content.pm.PackageManager
//import android.content.pm.ServiceInfo
//import android.os.Build
//import android.os.Handler
//import android.os.IBinder
//import android.os.Looper
//
//class AudioService : Service() {
//    companion object {
//        const val EXTRA_MODE = "mode"
//        const val EXTRA_HOST = "host"
//        const val EXTRA_CODE = "code"
//        const val ACTION_START = "com.naadsetu.android.START"
//        const val ACTION_STOP = "com.naadsetu.android.STOP"
//        private const val CHANNEL = "naad_audio"
//        private const val ID = 10
//        @Volatile internal var stats: AudioStats? = null
//            private set
//        @Volatile internal var status: String = "Ready — local diagnostics"
//            private set
//    }
//    private val handler = Handler(Looper.getMainLooper())
//    private val poll = object : Runnable {
//        override fun run() {
//            val next = AudioStats.read()
//            stats = next
//            if (next.error != 0) {
//                status = "Audio stopped: ${AudioEngine.nativeErrorText(next.error)} (${next.error}). Restart the test."
//                stopSelf()
//            } else if (next.mode != 0) {
//                if (next.network != 0) status = if (next.network == 2) "Connected — wireless audio running" else "Connecting to Arch Linux"
//                handler.postDelayed(this, 500)
//            }
//        }
//    }
//    override fun onBind(intent: Intent?): IBinder? = null
//    override fun onCreate() {
//        super.onCreate()
//        getSystemService(NotificationManager::class.java).createNotificationChannel(
//            NotificationChannel(CHANNEL, "Audio diagnostics", NotificationManager.IMPORTANCE_LOW))
//    }
//    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
//        if (intent?.action != ACTION_START) { stopSelf(); return START_NOT_STICKY }
//        val mode = intent.getIntExtra(EXTRA_MODE, 0)
//        val host = intent.getStringExtra(EXTRA_HOST).orEmpty()
//        val code = intent.getStringExtra(EXTRA_CODE).orEmpty()
//        if (mode !in 1..3) { stopSelf(); return START_NOT_STICKY }
//        if ((mode and 2) != 0 && checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
//            status = "Microphone permission required"; stopSelf(); return START_NOT_STICKY
//        }
//        handler.removeCallbacks(poll)
//        // Stop old streams before changing foreground-service type.
//        AudioEngine.nativeStop()
//        stats = null
//        try {
//            val notification = notification(mode)
//            if (Build.VERSION.SDK_INT >= 29) {
//                var type = 0
//                if ((mode and 1) != 0) type = type or ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK
//                if ((mode and 2) != 0 && Build.VERSION.SDK_INT >= 30) type = type or ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE
//                // API 29 has no microphone-specific foreground service type.
//                startForeground(ID, notification, type)
//            } else startForeground(ID, notification)
//            val result = AudioEngine.nativeStart(mode, host, code)
//            if (result != 0) {
//                status = "Audio start failed: ${AudioEngine.nativeErrorText(result)} ($result)"
//                stopSelf()
//            } else {
//                status = if (host.isNotEmpty()) "Connecting to Arch Linux" else when (mode) { 1 -> "Speaker test running"; 2 -> "Microphone test running"; else -> "Full-duplex test running" }
//                handler.post(poll)
//            }
//        } catch (e: Exception) {
//            status = "Could not start audio: ${e.message}"; stopSelf()
//        }
//        return START_NOT_STICKY
//    }
//    private fun notification(mode: Int): Notification {
//        val open = PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)
//        val stop = PendingIntent.getService(this, 1, Intent(this, AudioService::class.java).setAction(ACTION_STOP), PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)
//        val description = when(mode) { 1 -> "Speaker test active"; 2 -> "Microphone active"; else -> "Speaker and microphone active" }
//        return Notification.Builder(this, CHANNEL).setSmallIcon(R.drawable.ic_notification)
//            .setContentTitle("Naad Setu").setContentText(description).setContentIntent(open)
//            .setOngoing(true).setOnlyAlertOnce(true).addAction(Notification.Action.Builder(null, "Stop", stop).build()).build()
//    }
//    override fun onDestroy() {
//        handler.removeCallbacks(poll)
//        AudioEngine.nativeStop()
//        stats = null
//        if (status.endsWith("running") || status.startsWith("Connecting")) status = "Stopped"
//        stopForeground(STOP_FOREGROUND_REMOVE)
//        super.onDestroy()
//    }
//}
