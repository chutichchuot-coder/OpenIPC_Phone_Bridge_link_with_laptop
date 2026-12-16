package com.openipc.phonebridge.rawsent

import android.content.Intent
import android.os.Bundle
import android.view.Gravity
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.TextView
import androidx.activity.ComponentActivity
import androidx.core.content.ContextCompat

class MainActivity : ComponentActivity() {
    private lateinit var status: TextView
    private lateinit var host: EditText
    private lateinit var laptopPort: EditText
    private lateinit var listenPort: EditText

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        title = "OpenIPC Phone Bridge Raw Relay"

        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.TOP
            setPadding(28, 28, 28, 28)
        }
        root.addView(TextView(this).apply {
            text = "OpenIPC Phone Bridge - RAW relay"
            textSize = 23f
            setTextColor(0xffe9f3ff.toInt())
        })
        root.addView(TextView(this).apply {
            text = "Nhận RTP thô từ PixelPilot trên điện thoại và chuyển tiếp nguyên gói đến laptop.\n" +
                "Không xin quyền quay màn hình, không mã hóa lại, không giải mã video."
            textSize = 15f
            setTextColor(0xffaebdca.toInt())
            setPadding(0, 18, 0, 18)
        })

        host = field("Laptop IP, ví dụ 10.84.247.128")
        root.addView(host)
        laptopPort = field("Laptop UDP port", "47002", numeric = true)
        root.addView(laptopPort)
        listenPort = field("PixelPilot local UDP port", "47003", numeric = true)
        root.addView(listenPort)

        root.addView(Button(this).apply {
            text = "Start raw relay"
            setOnClickListener { startRelay() }
        })
        root.addView(Button(this).apply {
            text = "Stop relay"
            setOnClickListener { stopRelay() }
        })
        status = TextView(this).apply {
            text = "Chưa chạy raw relay."
            textSize = 15f
            setTextColor(0xff61dafb.toInt())
            setPadding(0, 24, 0, 0)
        }
        root.addView(status)
        setContentView(root)
    }

    private fun field(hintText: String, value: String = "", numeric: Boolean = false): EditText =
        EditText(this).apply {
            hint = hintText
            if (value.isNotEmpty()) setText(value)
            inputType = if (numeric) 2 else 1
            setSingleLine(true)
        }

    private fun startRelay() {
        val targetHost = host.text.toString().trim()
        val targetPort = laptopPort.text.toString().toIntOrNull()
        val inputPort = listenPort.text.toString().toIntOrNull()
        if (targetHost.isBlank() || targetPort !in 1..65535 || inputPort !in 1..65535) {
            status.text = "IP hoặc cổng không hợp lệ."
            return
        }
        val intent = Intent(this, RawRelayService::class.java).apply {
            action = RawRelayService.ACTION_START
            putExtra(RawRelayService.EXTRA_HOST, targetHost)
            putExtra(RawRelayService.EXTRA_TARGET_PORT, targetPort)
            putExtra(RawRelayService.EXTRA_LISTEN_PORT, inputPort)
        }
        ContextCompat.startForegroundService(this, intent)
        status.text = "Đang chuyển RTP thô từ :$inputPort đến $targetHost:$targetPort"
    }

    private fun stopRelay() {
        startService(Intent(this, RawRelayService::class.java).setAction(RawRelayService.ACTION_STOP))
        status.text = "Đã dừng raw relay."
    }
}
