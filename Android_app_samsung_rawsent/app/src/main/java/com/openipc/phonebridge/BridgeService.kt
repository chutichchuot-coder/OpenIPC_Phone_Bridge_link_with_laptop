package com.openipc.phonebridge.samsung

import android.app.Activity
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.media.projection.MediaProjectionManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.IBinder
import android.util.Log
import androidx.core.content.IntentCompat

class BridgeService : Service() {
    private var streamer: ScreenStreamer? = null
    private lateinit var notificationManager: NotificationManager
    private val mainHandler = Handler(Looper.getMainLooper())
    private var startupReported = false
    private var serviceDestroyed = false

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action != ACTION_START) return START_NOT_STICKY
        serviceDestroyed = false
        createChannel()
        val notification = buildNotification("Starting PixelPilot stream")

        startForeground(NOTIFICATION_ID, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION)

        try {
            streamer?.stop()
            val resultCode = intent.getIntExtra(EXTRA_RESULT_CODE, -1)
            val data = readProjectionData(intent)
            val host = intent.getStringExtra(EXTRA_DESTINATION)
                ?: return fail("Missing laptop IP")
            val port = intent.getIntExtra(EXTRA_PORT, DEFAULT_PORT)
            if (resultCode != Activity.RESULT_OK || data == null) {
                return fail("Capture token missing; tap Start and Allow screen capture again")
            }

            val manager = getSystemService(MEDIA_PROJECTION_SERVICE) as MediaProjectionManager
            val projection = requireNotNull(manager.getMediaProjection(resultCode, data)) {
                "Media projection unavailable"
            }
            startupReported = false
            streamer = ScreenStreamer(this, projection, host, port) { status ->
                publishStatus(status)
            }
            streamer?.start()
            mainHandler.postDelayed({
                if (!startupReported && !serviceDestroyed) {
                    publishStatus("Stream startup timeout")
                }
            }, 5000)
        } catch (error: Throwable) {
            Log.e(TAG, "Bridge service failed to start", error)
            fail("Service error: ${error.javaClass.simpleName}: ${error.message ?: "unknown"}")
        }
        return START_NOT_STICKY
    }

    private fun fail(message: String): Int {
        publishStatus(message)
        return START_NOT_STICKY
    }

    private fun publishStatus(status: String) {
        startupReported = true
        mainHandler.post {
            if (!serviceDestroyed && ::notificationManager.isInitialized) {
                notificationManager.notify(NOTIFICATION_ID, buildNotification(status))
            }
        }
    }

    override fun onDestroy() {
        serviceDestroyed = true
        mainHandler.removeCallbacksAndMessages(null)
        streamer?.stop()
        streamer = null
        super.onDestroy()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    private fun createChannel() {
        notificationManager = getSystemService(NotificationManager::class.java)
        notificationManager.createNotificationChannel(
            NotificationChannel(CHANNEL_ID, "OpenIPC bridge", NotificationManager.IMPORTANCE_LOW)
        )
    }

    private fun buildNotification(text: String): Notification = Notification.Builder(this, CHANNEL_ID)
        .setContentTitle("OpenIPC Phone Bridge")
        .setContentText(text.take(160))
        .setSmallIcon(android.R.drawable.presence_video_online)
        .setOngoing(true)
        .build()

    private fun readProjectionData(source: Intent): Intent? {
        return IntentCompat.getParcelableExtra(source, EXTRA_PROJECTION_DATA, Intent::class.java)
    }

    companion object {
        private const val TAG = "OpenIPCPhoneBridge"
        const val ACTION_START = "com.openipc.phonebridge.START"
        const val EXTRA_RESULT_CODE = "result_code"
        const val EXTRA_PROJECTION_DATA = "projection_data"
        const val EXTRA_DESTINATION = "destination"
        const val EXTRA_PORT = "port"
        const val CHANNEL_ID = "openipc_bridge"
        const val NOTIFICATION_ID = 47002
        const val DEFAULT_PORT = 47002
    }
}
