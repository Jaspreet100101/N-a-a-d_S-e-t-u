package com.naadsetu.android

import android.Manifest
import android.app.Activity
import android.app.AlertDialog
import android.content.Intent
import android.content.pm.PackageManager
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.media.AudioManager
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.text.InputType
import android.view.View
import android.view.WindowInsets
import android.widget.*

import kotlin.math.roundToInt


class MainActivity : Activity() {

    // ========================================================
    // Theme
    // ========================================================

    private val bg = Color.parseColor("#181310")
    private val panel = Color.parseColor("#30241E")
    private val ink = Color.parseColor("#FFE0C9")
    private val dim = Color.parseColor("#CAB5A8")
    private val accent = Color.parseColor("#FFC06D")
    private val green = Color.parseColor("#B1AE6A")

    private val handler = Handler(Looper.getMainLooper())


    // ========================================================
    // UI elements
    // ========================================================

    private lateinit var status: TextView
    private lateinit var deviceStatus: TextView
    private lateinit var deviceSpinner: Spinner

    private lateinit var speakerToggle: CheckBox
    private lateinit var micToggle: CheckBox

    private lateinit var connectButton: Button
    private lateinit var disconnectButton: Button
    private lateinit var passwordButton: Button


    // ========================================================
    // Discovery
    // ========================================================

    private var discovery: DeviceDiscovery? = null

    private data class SeenDevice(
        val device: NaadDevice,
        val lastSeen: Long
    )

    private val devices = linkedMapOf<String, SeenDevice>()

    private var shownDevices = emptyList<NaadDevice>()

    private var discoveryError = ""


    // ========================================================
    // Permission handling
    // ========================================================

    private var pendingMode = 0
    private var pendingHost = ""
    private var pendingKey = ""


    // ========================================================
    // UI polling
    // ========================================================

    private val poll = object : Runnable {

        override fun run() {

            refreshDevices()
            refreshControls()

            handler.postDelayed(this, 1000)
        }
    }


    // ========================================================
    // Activity initialization
    // ========================================================

    override fun onCreate(state: Bundle?) {

        super.onCreate(state)

        volumeControlStream = AudioManager.STREAM_MUSIC

        pendingMode = state?.getInt("pendingMode") ?: 0
        pendingHost = state?.getString("pendingHost") ?: ""
        pendingKey = state?.getString("pendingKey") ?: ""

        val scroller = ScrollView(this).apply {

            setBackgroundColor(bg)
            isFillViewport = true
        }

        val root = LinearLayout(this).apply {

            orientation = LinearLayout.VERTICAL

            setPadding(
                dp(20),
                dp(20),
                dp(20),
                dp(20)
            )
        }

        scroller.addView(root)

        if (Build.VERSION.SDK_INT >= 35) {

            root.setOnApplyWindowInsetsListener { view, insets ->

                val bars = insets.getInsets(
                    WindowInsets.Type.systemBars() or
                            WindowInsets.Type.displayCutout()
                )

                view.setPadding(
                    dp(20) + bars.left,
                    dp(20) + bars.top,
                    dp(20) + bars.right,
                    dp(20) + bars.bottom
                )

                insets
            }
        }

        // Title

        root.addView(
            text("Naad Setu", 32, ink, true)
        )

        add(
            root,
            text("Wireless audio bridge", 14, dim),
            4
        )

        status = text(
            "Disconnected",
            15,
            green
        )

        add(root, status, 16)


        // ====================================================
        // Available computers
        // ====================================================

        val deviceSection = section(
            root,
            "Available devices"
        )

        deviceStatus = text(
            "Searching for computers...",
            14,
            dim
        )

        add(deviceSection, deviceStatus, 8)

        deviceSpinner = Spinner(this).apply {

            visibility = View.GONE
        }

        add(deviceSection, deviceSpinner, 8)


        // ====================================================
        // Audio options
        // ====================================================

        val audioSection = section(
            root,
            "Audio devices"
        )

        speakerToggle = toggle(
            "Speaker",
            state?.getBoolean("speaker", true) ?: true
        )

        micToggle = toggle(
            "Microphone",
            state?.getBoolean("mic", true) ?: true
        )

        add(audioSection, speakerToggle, 8)
        add(audioSection, micToggle, 4)

        speakerToggle.setOnCheckedChangeListener { _, _ ->
            refreshControls()
        }

        micToggle.setOnCheckedChangeListener { _, _ ->
            refreshControls()
        }


        // ====================================================
        // Connection controls
        // ====================================================

        connectButton = action("Connect") {

            connect()
        }

        add(root, connectButton, 20)

        disconnectButton = action("Disconnect") {

            stopService(
                Intent(this, AudioService::class.java)
            )

            refreshControls()

        }.apply {

            backgroundTintList =
                ColorStateList.valueOf(panel)

            setTextColor(ink)
        }

        add(root, disconnectButton, 8)

        passwordButton = action("Password settings") {

            showPasswordDialog()

        }.apply {

            backgroundTintList =
                ColorStateList.valueOf(panel)

            setTextColor(dim)
        }

        add(root, passwordButton, 8)

        setContentView(scroller)

        root.requestApplyInsets()

        refreshControls()
    }


    // ========================================================
    // Activity lifecycle
    // ========================================================

    override fun onStart() {

        super.onStart()

        devices.clear()
        discoveryError = ""

        discovery = DeviceDiscovery(

            onDeviceFound = { device ->

                devices[device.ip] = SeenDevice(
                    device,
                    SystemClock.elapsedRealtime()
                )

                refreshDevices()
                refreshControls()
            },

            onError = { message ->

                discoveryError = message

                refreshDevices()
            }

        ).also {

            it.start()
        }

        handler.post(poll)
    }

    override fun onStop() {

        handler.removeCallbacks(poll)

        discovery?.stop()
        discovery = null

        super.onStop()
    }

    override fun onSaveInstanceState(outState: Bundle) {

        outState.putInt(
            "pendingMode",
            pendingMode
        )

        outState.putString(
            "pendingHost",
            pendingHost
        )

        outState.putString(
            "pendingKey",
            pendingKey
        )

        outState.putBoolean(
            "speaker",
            speakerToggle.isChecked
        )

        outState.putBoolean(
            "mic",
            micToggle.isChecked
        )

        super.onSaveInstanceState(outState)
    }


    // ========================================================
    // Device list
    // ========================================================

    private fun refreshDevices() {

        val now = SystemClock.elapsedRealtime()

        // Remove computers that haven't announced
        // themselves in the last five seconds.
        devices.entries.removeAll {

            now - it.value.lastSeen > 5000
        }

        val updated = devices.values
            .map { it.device }
            .sortedBy { it.name }

        // Avoid rebuilding the UI every second
        // when the device list hasn't changed.
        if (updated != shownDevices) {

            val previous = deviceSpinner.selectedItem
                    as? NaadDevice

            shownDevices = updated

            val adapter = ArrayAdapter(
                this,
                android.R.layout.simple_spinner_item,
                updated
            )

            adapter.setDropDownViewResource(
                android.R.layout.simple_spinner_dropdown_item
            )

            deviceSpinner.adapter = adapter

            if (updated.isNotEmpty()) {

                val previousIndex = updated.indexOfFirst {

                    it.ip == previous?.ip
                }

                val savedName = getPreferences(MODE_PRIVATE)
                    .getString("lastDevice", "")

                val savedIndex = updated.indexOfFirst {

                    it.name == savedName
                }

                deviceSpinner.setSelection(

                    when {
                        previousIndex >= 0 -> previousIndex
                        savedIndex >= 0 -> savedIndex
                        else -> 0
                    }
                )
            }
        }

        deviceSpinner.visibility =

            if (updated.isEmpty()) {
                View.GONE
            } else {
                View.VISIBLE
            }

        val message = when {

            discoveryError.isNotEmpty() ->
                "Discovery error: $discoveryError"

            updated.isEmpty() ->
                "Searching for computers..."

            updated.size == 1 ->
                "1 computer available"

            else ->
                "${updated.size} computers available"
        }

        if (deviceStatus.text.toString() != message) {

            deviceStatus.text = message
        }
    }


    // ========================================================
    // Password
    // ========================================================

    private fun loadPassword(): String {

        return getPreferences(MODE_PRIVATE)
            .getString("password", "7993")
            ?: "7993"
    }

    private fun passwordToKey(password: String): String {

        // Same conversion as the Linux passwordKey()
        // function. Retains compatibility with link.hpp.

        var key = 0L

        for (character in password) {

            key = (key shl 8) or character.code.toLong()
        }

        return key.toString(16).padStart(16, '0')
    }

    private fun showPasswordDialog() {

        val input = EditText(this).apply {

            inputType =
                InputType.TYPE_CLASS_NUMBER or
                        InputType.TYPE_NUMBER_VARIATION_PASSWORD

            setSingleLine(true)

            hint = "4-8 digit password"

            setText(loadPassword())

            setSelection(length())
        }

        val dialog = AlertDialog.Builder(this)
            .setTitle("Connection password")
            .setMessage("Use the same password configured on Linux.")
            .setView(input)
            .setNegativeButton("Cancel", null)
            .setPositiveButton("Save", null)
            .create()

        dialog.setOnShowListener {

            dialog.getButton(
                AlertDialog.BUTTON_POSITIVE
            ).setOnClickListener {

                val password = input.text.toString()

                if (!password.matches(
                        Regex("[0-9]{4,8}")
                    )) {

                    input.error = "Use 4 to 8 digits"

                    return@setOnClickListener
                }

                getPreferences(MODE_PRIVATE)
                    .edit()
                    .putString("password", password)
                    .apply()

                Toast.makeText(
                    this,
                    "Password saved",
                    Toast.LENGTH_SHORT
                ).show()

                dialog.dismiss()
            }
        }

        dialog.show()
    }


    // ========================================================
    // Connect
    // ========================================================

    private fun connect() {

        val device = deviceSpinner.selectedItem
                as? NaadDevice

        if (device == null) {

            Toast.makeText(
                this,
                "No computer available",
                Toast.LENGTH_SHORT
            ).show()

            return
        }

        var mode = 0

        if (speakerToggle.isChecked) {
            mode = mode or 1
        }

        if (micToggle.isChecked) {
            mode = mode or 2
        }

        if (mode == 0) {

            Toast.makeText(
                this,
                "Select at least one audio device",
                Toast.LENGTH_SHORT
            ).show()

            return
        }

        val key = passwordToKey(
            loadPassword()
        )

        getPreferences(MODE_PRIVATE)
            .edit()
            .putString("lastDevice", device.name)
            .apply()

        startMode(
            mode,
            device.ip,
            key
        )
    }


    // ========================================================
    // Microphone permission
    // ========================================================

    private fun startMode(
        mode: Int,
        host: String,
        key: String
    ) {

        if ((mode and 2) != 0 &&
            checkSelfPermission(
                Manifest.permission.RECORD_AUDIO
            ) != PackageManager.PERMISSION_GRANTED) {

            pendingMode = mode
            pendingHost = host
            pendingKey = key

            requestPermissions(
                arrayOf(
                    Manifest.permission.RECORD_AUDIO
                ),
                1
            )

            return
        }

        launch(mode, host, key)
    }

    private fun launch(
        mode: Int,
        host: String,
        key: String
    ) {

        try {

            val intent = Intent(
                this,
                AudioService::class.java
            ).apply {

                action = AudioService.ACTION_START

                putExtra(
                    AudioService.EXTRA_MODE,
                    mode
                )

                putExtra(
                    AudioService.EXTRA_HOST,
                    host
                )

                putExtra(
                    AudioService.EXTRA_CODE,
                    key
                )
            }

            startForegroundService(intent)

            status.text = "Connecting..."

            connectButton.isEnabled = false

        } catch (e: Exception) {

            Toast.makeText(
                this,
                "Connection failed: ${e.message}",
                Toast.LENGTH_LONG
            ).show()
        }
    }

    override fun onRequestPermissionsResult(
        requestCode: Int,
        permissions: Array<out String>,
        grantResults: IntArray
    ) {

        super.onRequestPermissionsResult(
            requestCode,
            permissions,
            grantResults
        )

        if (requestCode != 1) return

        val mode = pendingMode
        val host = pendingHost
        val key = pendingKey

        pendingMode = 0
        pendingHost = ""
        pendingKey = ""

        if (grantResults.firstOrNull() ==
            PackageManager.PERMISSION_GRANTED &&
            mode != 0) {

            launch(mode, host, key)

        } else {

            Toast.makeText(
                this,
                "Microphone permission denied",
                Toast.LENGTH_LONG
            ).show()
        }
    }


    // ========================================================
    // Connection status
    // ========================================================

    private fun refreshControls() {

        val serviceStatus = AudioService.status

        val active =
            (AudioService.stats?.mode ?: 0) != 0 ||
                    serviceStatus.startsWith("Connecting")

        val connected =
            AudioService.stats?.network == 2

        if (status.text.toString() != serviceStatus) {

            status.text = serviceStatus
        }

        status.setTextColor(
            if (connected) green else dim
        )

        connectButton.isEnabled =
            !active &&
                    shownDevices.isNotEmpty() &&
                    (speakerToggle.isChecked ||
                            micToggle.isChecked)

        disconnectButton.visibility =

            if (active) {
                View.VISIBLE
            } else {
                View.GONE
            }

        deviceSpinner.isEnabled = !active
        speakerToggle.isEnabled = !active
        micToggle.isEnabled = !active
        passwordButton.isEnabled = !active
    }


    // ========================================================
    // UI utilities
    // ========================================================

    private fun dp(value: Int): Int {

        return (
                value * resources.displayMetrics.density
                ).roundToInt()
    }

    private fun text(
        value: String,
        size: Int,
        color: Int,
        bold: Boolean = false
    ): TextView = TextView(this).apply {

        text = value
        textSize = size.toFloat()

        setTextColor(color)

        if (bold) {

            setTypeface(
                typeface,
                Typeface.BOLD
            )
        }
    }

    private fun toggle(
        label: String,
        checked: Boolean
    ): CheckBox = CheckBox(this).apply {

        text = label

        textSize = 17f

        isChecked = checked

        setTextColor(ink)

        buttonTintList =
            ColorStateList.valueOf(accent)
    }

    private fun action(
        label: String,
        click: () -> Unit
    ): Button = Button(this).apply {

        text = label

        isAllCaps = false

        setTextColor(bg)

        backgroundTintList =
            ColorStateList.valueOf(accent)

        minHeight = dp(48)

        setOnClickListener {
            click()
        }
    }

    private fun add(
        parent: LinearLayout,
        view: View,
        margin: Int
    ) {

        parent.addView(
            view,
            LinearLayout.LayoutParams(
                -1,
                -2
            ).apply {

                topMargin = dp(margin)
            }
        )
    }

    private fun section(
        root: LinearLayout,
        title: String
    ): LinearLayout = LinearLayout(this).apply {

        orientation = LinearLayout.VERTICAL

        setPadding(
            dp(16),
            dp(16),
            dp(16),
            dp(16)
        )

        background = GradientDrawable().apply {

            setColor(panel)

            cornerRadius = dp(12).toFloat()
        }

        addView(
            text(title, 19, ink, true)
        )

        add(root, this, 16)
    }
}









//package com.naadsetu.android
//
//import android.Manifest
//import android.app.Activity
//import android.content.Intent
//import android.content.pm.PackageManager
//import android.content.res.ColorStateList
//import android.graphics.Color
//import android.graphics.Typeface
//import android.graphics.drawable.GradientDrawable
//import android.media.AudioManager
//import android.os.Build
//import android.os.Bundle
//import android.os.Handler
//import android.os.Looper
//import android.view.View
//import android.view.WindowInsets
//import android.widget.Button
//import android.widget.EditText
//import android.text.InputType
//import android.widget.LinearLayout
//import android.widget.ProgressBar
//import android.widget.ScrollView
//import android.widget.TextView
//import kotlin.math.roundToInt
//
//class MainActivity : Activity() {
//    private val bg = Color.parseColor("#181310")
//    private val panel = Color.parseColor("#30241E")
//    private val ink = Color.parseColor("#FFE0C9")
//    private val dim = Color.parseColor("#CAB5A8")
//    private val accent = Color.parseColor("#FFC06D")
//    private val green = Color.parseColor("#B1AE6A")
//    private val handler = Handler(Looper.getMainLooper())
//    private lateinit var status: TextView
//    private lateinit var speaker: TextView
//    private lateinit var mic: TextView
//    private lateinit var level: ProgressBar
//    private lateinit var stop: Button
//    private var pendingMode = 0
//    private var pendingHost = ""
//    private var pendingCode = ""
//    private lateinit var host: EditText
//    private lateinit var code: EditText
//    private lateinit var networkStats: TextView
//    private val poll = object : Runnable {
//        override fun run() { refresh(); handler.postDelayed(this, 1000) }
//    }
//    override fun onCreate(state: Bundle?) {
//        super.onCreate(state)
//        pendingMode = state?.getInt("pendingMode") ?: 0
//        pendingHost = state?.getString("pendingHost") ?: ""
//        pendingCode = state?.getString("pendingCode") ?: ""
//        volumeControlStream = AudioManager.STREAM_MUSIC
//        val scroller = ScrollView(this).apply { setBackgroundColor(bg); isFillViewport = true }
//        val root = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(20), dp(20), dp(20), dp(20)) }
//        scroller.addView(root)
//        // Android 15 enforces edge-to-edge for target 35; keep controls clear of system bars.
//        if (Build.VERSION.SDK_INT >= 35) {
//            root.setOnApplyWindowInsetsListener { v, insets ->
//                val bars = insets.getInsets(WindowInsets.Type.systemBars() or WindowInsets.Type.displayCutout())
//                v.setPadding(dp(20)+bars.left, dp(20)+bars.top, dp(20)+bars.right, dp(20)+bars.bottom)
//                insets
//            }
//        }
//        root.addView(text("Naad Setu", 30, ink, true))
//        root.addView(text("PHASE 3  /  WIRELESS AUDIO", 12, accent, true))
//        status = text("Ready", 15, green, false)
//        add(root, status, 16)
//        val connection = section(root, "Connect to Arch Linux")
//        host = field("PC IPv4 address (e.g. 192.168.43.120)").apply {
//            setText(state?.getString("host") ?: getPreferences(MODE_PRIVATE).getString("host", ""))
//        }
//        code = field("16-character connection code").apply { setText(state?.getString("code") ?: "") }
//        add(connection, host, 8); add(connection, code, 8)
//        add(connection, action("Connect speaker + microphone") { connect(3) }, 8)
//        add(connection, action("Connect speaker only") { connect(1) }, 8)
//        add(connection, action("Connect microphone only") { connect(2) }, 8)
//        networkStats = text("Disconnected", 13, dim, false); add(connection, networkStats, 10)
//        add(connection, text("Trusted local hotspot only. Audio and the connection code are not encrypted in this build.", 12, dim, false), 8)
//        val sp = section(root, "Speaker")
//        speaker = text("Inactive", 14, dim, false); sp.addView(speaker)
//        add(sp, action("Play 400 Hz test tone") { startMode(1) }, 12)
//        val mi = section(root, "Microphone")
//        mic = text("Inactive", 14, dim, false); mi.addView(mic)
//        level = ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal).apply {
//            max = 100; progressTintList = ColorStateList.valueOf(green); progressBackgroundTintList = ColorStateList.valueOf(bg)
//            contentDescription = "Microphone peak level"
//        }
//        add(mi, level, 10)
//        add(mi, action("Test microphone") { startMode(2) }, 10)
//        add(root, action("Test both simultaneously") { startMode(3) }, 16)
//        stop = action("Stop audio") { stopService(Intent(this, AudioService::class.java)); refresh() }.apply {
//            backgroundTintList = ColorStateList.valueOf(panel); setTextColor(ink)
//        }
//        add(root, stop, 8)
//        if (Build.VERSION.SDK_INT >= 33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
//            add(root, action("Allow audio status notification") { requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), 2) }, 8)
//        }
//        add(root, text("Local test buttons disconnect networking. Use low volume or headphones during full-duplex use: echo cancellation is not implemented. Stop audio here or from the notification.", 13, dim, false), 16)
//        setContentView(scroller)
//        root.requestApplyInsets()
//    }
//    override fun onSaveInstanceState(outState: Bundle) {
//        outState.putInt("pendingMode", pendingMode); outState.putString("pendingHost", pendingHost); outState.putString("pendingCode", pendingCode)
//        outState.putString("host", host.text.toString()); outState.putString("code", code.text.toString()); super.onSaveInstanceState(outState)
//    }
//    override fun onStart() { super.onStart(); handler.post(poll) }
//    override fun onStop() { handler.removeCallbacks(poll); super.onStop() }
//    private fun field(hintText: String) = EditText(this).apply {
//        hint = hintText; setHintTextColor(dim); setTextColor(ink); setSingleLine(true)
//        inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
//    }
//    private fun connect(mode: Int) {
//        val h = host.text.toString().trim(); val c = code.text.toString().trim()
//        val parts = h.split('.')
//        if (parts.size != 4 || parts.any { it.toIntOrNull() !in 0..255 || it.isEmpty() || it.any { ch -> ch !in '0'..'9' } || (it.length > 1 && it[0] == '0') }) {
//            host.error = "Enter a valid PC IPv4 address"; return
//        }
//        if (!c.matches(Regex("[0-9a-fA-F]{16}")) || c.all { it == '0' }) { code.error = "Enter the code printed on Arch"; return }
//        getPreferences(MODE_PRIVATE).edit().putString("host", h).apply()
//        startMode(mode, h, c)
//    }
//    private fun startMode(mode: Int, host: String = "", code: String = "") {
//        if ((mode and 2) != 0 && checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
//            pendingMode = mode; pendingHost = host; pendingCode = code
//            requestPermissions(arrayOf(Manifest.permission.RECORD_AUDIO), 1)
//            return
//        }
//        launch(mode, host, code)
//    }
//    private fun launch(mode: Int, host: String, code: String) {
//        try {
//            startForegroundService(Intent(this, AudioService::class.java).setAction(AudioService.ACTION_START).putExtra(AudioService.EXTRA_MODE, mode).putExtra(AudioService.EXTRA_HOST, host).putExtra(AudioService.EXTRA_CODE, code))
//        } catch (e: Exception) { status.text = "Start failed: ${e.message}" }
//    }
//    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
//        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
//        if (requestCode == 1) {
//            val mode = pendingMode; val h = pendingHost; val c = pendingCode; pendingMode = 0; pendingHost = ""; pendingCode = ""
//            if (grantResults.firstOrNull() == PackageManager.PERMISSION_GRANTED && mode != 0) launch(mode, h, c)
//            else android.widget.Toast.makeText(this, "Microphone permission denied", android.widget.Toast.LENGTH_LONG).show()
//        }
//    }
//    private fun refresh() {
//        val s = AudioService.stats
//        status.text = AudioService.status
//        speaker.text = if (s == null || (s.mode and 1) == 0) "Inactive" else "${s.speaker.describe()}\nProcessed: ${s.outFrames} frames"
//        val peak = if (s == null) 0 else (s.peak * 100.0 / 32768).roundToInt().coerceIn(0,100)
//        mic.text = if (s == null || (s.mode and 2) == 0) "Inactive" else "${s.microphone.describe()}\nCaptured: ${s.inFrames} frames • Peak $peak%"
//        level.progress = peak
//        networkStats.text = when (s?.network) {
//            1 -> "Waiting for Arch — check address, code and UDP port 5000"
//            2 -> "Connected • Opus / UDP\nSent: ${s.sent} packets • Received: ${s.received}\nMissing: ${s.lost} • Buffer underruns: ${s.underruns}"
//            else -> "Disconnected"
//        }
//        stop.isEnabled = s != null
//    }
//    private fun dp(x: Int) = (x * resources.displayMetrics.density).roundToInt()
//    private fun text(value: String, size: Int, color: Int, bold: Boolean): TextView = TextView(this).apply {
//        text = value; textSize = size.toFloat(); setTextColor(color)
//        if (bold) setTypeface(typeface, Typeface.BOLD)
//    }
//    private fun action(label: String, click: () -> Unit) = Button(this).apply {
//        text = label; isAllCaps = false; setTextColor(bg); backgroundTintList = ColorStateList.valueOf(accent)
//        setOnClickListener { click() }; minHeight = dp(48)
//    }
//    private fun add(parent: LinearLayout, view: View, margin: Int) {
//        parent.addView(view, LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(margin) })
//    }
//    private fun section(root: LinearLayout, title: String): LinearLayout = LinearLayout(this).apply {
//        orientation = LinearLayout.VERTICAL; setPadding(dp(16),dp(16),dp(16),dp(16))
//        background = GradientDrawable().apply { setColor(panel); cornerRadius = dp(12).toFloat() }
//        addView(text(title, 20, ink, true)); add(root, this, 16)
//    }
//}
