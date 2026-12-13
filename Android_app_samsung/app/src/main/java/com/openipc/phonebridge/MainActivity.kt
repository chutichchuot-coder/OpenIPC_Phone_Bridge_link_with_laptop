package com.openipc.phonebridge.samsung

import android.Manifest
import android.app.Activity
import android.content.Intent
import android.content.pm.PackageManager
import android.media.projection.MediaProjectionManager
import android.os.Build
import android.os.Bundle
import android.view.Gravity
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.TextView
import androidx.activity.ComponentActivity
import androidx.activity.result.contract.ActivityResultContracts
import androidx.core.app.ActivityCompat
import androidx.core.content.ContextCompat

class MainActivity : ComponentActivity() {
    private val notificationRequest = 902
    private var projectionResultCode: Int? = null
    private var projectionData: Intent? = null
    private var startAfterProjection = false
    private var projectionRequestInFlight = false
    private lateinit var status: TextView
    private lateinit var destination: EditText
    private lateinit var port: EditText
    private val projectionLauncher = registerForActivityResult(
        ActivityResultContracts.StartActivityForResult()
    ) { result ->
        projectionRequestInFlight = false
        val data = result.data
        if (result.resultCode == Activity.RESULT_OK && data != null) {
            projectionResultCode = result.resultCode
            projectionData = Intent(data)
            status.text = "Capture allowed. Enter the laptop IP and press Start."
            if (startAfterProjection) {
                startAfterProjection = false
                startBridge()
            }
        } else {
            startAfterProjection = false
            projectionResultCode = null
            projectionData = null
            status.text = "Screen capture permission denied."
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        title = "OpenIPC Phone Bridge"

        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.TOP
            setPadding(28, 28, 28, 28)
        }

        root.addView(TextView(this).apply {
            text = "OpenIPC Phone Bridge"
            textSize = 24f
            setTextColor(0xffe9f3ff.toInt())
        })

        root.addView(TextView(this).apply {
            text = "1) Enable the phone 5 GHz hotspot.\n" +
                "2) Connect the laptop to that hotspot.\n" +
                "3) Enter the laptop IP below.\n" +
                "PixelPilot keeps receiving WFB-NG through RTL8812AU; this app only mirrors the PixelPilot screen."
            textSize = 15f
            setTextColor(0xffaebdca.toInt())
            setPadding(0, 20, 0, 20)
        })

        destination = EditText(this).apply {
            hint = "Laptop IP, for example 192.168.43.100"
            inputType = 1
            setSingleLine(true)
        }
        root.addView(destination)

        port = EditText(this).apply {
            hint = "UDP port"
            setText("47002")
            inputType = 2
            setSingleLine(true)
        }
        root.addView(port)

        root.addView(Button(this).apply {
            text = "Allow screen capture"
            setOnClickListener { requestProjection() }
        })
        root.addView(Button(this).apply {
            text = "Start PixelPilot stream"
            setOnClickListener { startBridge() }
        })
        root.addView(Button(this).apply {
            text = "Stop stream"
            setOnClickListener { stopService(Intent(this@MainActivity, BridgeService::class.java)) }
        })

        status = TextView(this).apply {
            text = "Screen capture permission not granted."
            textSize = 15f
            setTextColor(0xff61dafb.toInt())
            setPadding(0, 24, 0, 0)
        }
        root.addView(status)

        setContentView(root)
        if (Build.VERSION.SDK_INT >= 33 &&
            ContextCompat.checkSelfPermission(this, Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
        ) {
            ActivityCompat.requestPermissions(this, arrayOf(Manifest.permission.POST_NOTIFICATIONS), notificationRequest)
        }
    }

    private fun requestProjection() {
        if (projectionRequestInFlight) return
        val manager = getSystemService(MEDIA_PROJECTION_SERVICE) as MediaProjectionManager
        projectionRequestInFlight = true
        projectionLauncher.launch(manager.createScreenCaptureIntent())
    }

    private fun startBridge() {
        val resultCode = projectionResultCode
        val data = projectionData
        val host = destination.text.toString().trim()
        val targetPort = port.text.toString().trim().toIntOrNull()
        if (resultCode == null || data == null) {
            startAfterProjection = true
            status.text = "Choose Start now in the screen capture dialog."
            requestProjection()
            return
        }
        if (host.isBlank() || targetPort !in 1..65535) {
            status.text = "Invalid laptop IP or UDP port."
            return
        }

        val intent = Intent(this, BridgeService::class.java).apply {
            action = BridgeService.ACTION_START
            putExtra(BridgeService.EXTRA_RESULT_CODE, resultCode)
            putExtra(BridgeService.EXTRA_PROJECTION_DATA, data)
            putExtra(BridgeService.EXTRA_DESTINATION, host)
            putExtra(BridgeService.EXTRA_PORT, targetPort)
        }
        ContextCompat.startForegroundService(this, intent)
        projectionResultCode = null
        projectionData = null
        status.text = "Streaming to $host:$targetPort"
    }

}
