package com.openipc.phonebridge.rawsent

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress
import java.util.concurrent.atomic.AtomicBoolean

class RawRelayService : Service() {
    private val running = AtomicBoolean(false)
    private var relayThread: Thread? = null
    private var socket: DatagramSocket? = null
    private lateinit var notifications: NotificationManager

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP) {
            stopRelay()
            stopSelf()
            return START_NOT_STICKY
        }
        if (intent?.action != ACTION_START) return START_NOT_STICKY

        createChannel()
        val host = intent.getStringExtra(EXTRA_HOST) ?: return fail("Thiếu IP laptop")
        val targetPort = intent.getIntExtra(EXTRA_TARGET_PORT, 47002)
        val listenPort = intent.getIntExtra(EXTRA_LISTEN_PORT, 47003)
        startForegroundCompat("Đang chuẩn bị raw relay")
        stopRelay()
        running.set(true)
        relayThread = Thread({ relayLoop(host, targetPort, listenPort) }, "opb-raw-relay")
            .also { it.start() }
        return START_NOT_STICKY
    }

    private fun relayLoop(host: String, targetPort: Int, listenPort: Int) {
        try {
            val target = InetAddress.getByName(host)
            DatagramSocket(listenPort).also {
                socket = it
                it.reuseAddress = true
                it.receiveBufferSize = 4 * 1024 * 1024
            }
            val receive = ByteArray(65535)
            publish("Raw relay ready: :$listenPort -> $host:$targetPort")
            while (running.get()) {
                val packet = DatagramPacket(receive, receive.size)
                socket?.receive(packet) ?: break
                packet.address = target
                packet.port = targetPort
                socket?.send(packet)
            }
        } catch (error: Throwable) {
            if (running.get()) publish("Raw relay error: ${error.javaClass.simpleName}")
        } finally {
            socket?.close()
            socket = null
            running.set(false)
        }
    }

    private fun stopRelay() {
        running.set(false)
        socket?.close()
        relayThread?.join(500)
        relayThread = null
    }

    private fun fail(message: String): Int {
        publish(message)
        stopSelf()
        return START_NOT_STICKY
    }

    private fun createChannel() {
        notifications = getSystemService(NotificationManager::class.java)
        notifications.createNotificationChannel(
            NotificationChannel(CHANNEL_ID, "OpenIPC raw relay", NotificationManager.IMPORTANCE_LOW)
        )
    }

    private fun startForegroundCompat(text: String) {
        val notification = buildNotification(text)
        if (Build.VERSION.SDK_INT >= 34) {
            startForeground(NOTIFICATION_ID, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC)
        } else {
            startForeground(NOTIFICATION_ID, notification)
        }
    }

    private fun publish(text: String) {
        if (::notifications.isInitialized) notifications.notify(NOTIFICATION_ID, buildNotification(text))
    }

    private fun buildNotification(text: String): Notification =
        Notification.Builder(this, CHANNEL_ID)
            .setContentTitle("OpenIPC Phone Bridge RAW")
            .setContentText(text.take(160))
            .setSmallIcon(android.R.drawable.presence_video_online)
            .setOngoing(true)
            .build()

    override fun onDestroy() {
        stopRelay()
        super.onDestroy()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    companion object {
        const val ACTION_START = "com.openipc.phonebridge.rawsent.START"
        const val ACTION_STOP = "com.openipc.phonebridge.rawsent.STOP"
        const val EXTRA_HOST = "host"
        const val EXTRA_TARGET_PORT = "target_port"
        const val EXTRA_LISTEN_PORT = "listen_port"
        private const val CHANNEL_ID = "openipc_raw_relay"
        private const val NOTIFICATION_ID = 47003
    }
}
