package com.openipc.phonebridge.samsung

import android.content.Context
import android.hardware.display.DisplayManager
import android.hardware.display.VirtualDisplay
import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaFormat
import android.media.projection.MediaProjection
import android.net.ConnectivityManager
import android.os.Handler
import android.os.HandlerThread
import android.util.Log
import android.view.Surface
import java.util.concurrent.atomic.AtomicBoolean

class ScreenStreamer(
    private val context: Context,
    private val projection: MediaProjection,
    private val host: String,
    private val port: Int,
    private val onStatus: (String) -> Unit = {}
) {
    private val running = AtomicBoolean(false)
    private val thread = HandlerThread("openipc-bridge-encoder")
    private lateinit var handler: Handler
    private var codec: MediaCodec? = null
    private var inputSurface: Surface? = null
    private var display: VirtualDisplay? = null
    private var sendFailureReported = false
    private val projectionCallback = object : MediaProjection.Callback() {
        override fun onStop() {
            if (!running.getAndSet(false)) return
            onStatus("Screen capture stopped")
            if (::handler.isInitialized) handler.post { release() } else release()
        }
    }

    fun start() {
        if (!running.compareAndSet(false, true)) return
        onStatus("Encoder thread launching")
        thread.start()
        handler = Handler(thread.looper)
        handler.post { setupAndDrain() }
    }

    fun stop() {
        if (!running.getAndSet(false)) return
        if (::handler.isInitialized) handler.post { release() }
        else release()
    }

    private fun setupAndDrain() {
        try {
            onStatus("Encoder thread started")
            useSystemNetworkRoute()
            val metrics = context.resources.displayMetrics
            val width = even((metrics.widthPixels * 0.75f).toInt().coerceIn(640, 1280))
            val height = even((metrics.heightPixels * width.toFloat() / metrics.widthPixels).toInt().coerceIn(360, 720))
            val bitrate = if (width >= 1280) 9_000_000 else 5_000_000

            check(NativeBridge.start(host, port)) { "Không mở được UDP tới $host:$port" }
            onStatus("UDP ready: $host:$port")
            val format = MediaFormat.createVideoFormat(MediaFormat.MIMETYPE_VIDEO_AVC, width, height).apply {
                setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface)
                setInteger(MediaFormat.KEY_BIT_RATE, bitrate)
                setInteger(MediaFormat.KEY_FRAME_RATE, 60)
                setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 1)
                setInteger(MediaFormat.KEY_LATENCY, 0)
                if (android.os.Build.VERSION.SDK_INT >= 30) setInteger(MediaFormat.KEY_MAX_B_FRAMES, 0)
            }

            onStatus("Creating H.264 encoder")
            codec = MediaCodec.createEncoderByType(MediaFormat.MIMETYPE_VIDEO_AVC).also {
                it.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
                inputSurface = it.createInputSurface()
                it.start()
            }
            onStatus("Encoder ready")
            projection.registerCallback(projectionCallback, handler)
            display = projection.createVirtualDisplay(
                "OpenIPC Phone Bridge",
                width,
                height,
                metrics.densityDpi,
                DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR,
                inputSurface,
                null,
                handler
            )
            onStatus("Screen capture attached")

            val info = MediaCodec.BufferInfo()
            while (running.get()) {
                val index = codec?.dequeueOutputBuffer(info, 10_000) ?: break
                when {
                    index >= 0 -> {
                        val buffer = codec?.getOutputBuffer(index)
                        if (buffer != null && info.size > 0) {
                            val data = ByteArray(info.size)
                            buffer.position(info.offset)
                            buffer.limit(info.offset + info.size)
                            buffer.get(data)
                            val key = (info.flags and MediaCodec.BUFFER_FLAG_KEY_FRAME) != 0
                            if (!NativeBridge.sendAccessUnit(data, 0, data.size, info.presentationTimeUs, key)) {
                                reportSendFailure()
                            }
                        }
                        codec?.releaseOutputBuffer(index, false)
                    }
                    index == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED -> {
                        // Some Android encoders expose SPS/PPS only through the
                        // output format. Send them before the first IDR frame.
                        val outputFormat = codec?.outputFormat
                        listOf("csd-0", "csd-1").forEach { key ->
                            val source = outputFormat?.getByteBuffer(key)
                            if (source != null) {
                                val copy = source.duplicate()
                                val bytes = ByteArray(copy.remaining())
                                copy.get(bytes)
                                if (bytes.isNotEmpty()) {
                                    if (!NativeBridge.sendAccessUnit(bytes, 0, bytes.size, 0L, true)) {
                                        reportSendFailure()
                                    }
                                }
                            }
                        }
                    }
                }
            }
        } catch (error: Throwable) {
            Log.e(TAG, "Screen streamer stopped", error)
            onStatus("Stream error: ${error.javaClass.simpleName}: ${error.message ?: "unknown"}")
            release()
        }
    }

    private fun useSystemNetworkRoute() {
        val connectivity = context.getSystemService(ConnectivityManager::class.java)
        if (connectivity.bindProcessToNetwork(null)) {
            onStatus("System network route selected")
        }
    }

    private fun reportSendFailure() {
        if (sendFailureReported) return
        sendFailureReported = true
        onStatus("UDP send failed: $host:$port")
    }

    private fun release() {
        runCatching { projection.unregisterCallback(projectionCallback) }
        display?.let { runCatching { it.release() } }
        display = null
        inputSurface?.let { runCatching { it.release() } }
        inputSurface = null
        codec?.let {
            runCatching { it.stop() }
            runCatching { it.release() }
        }
        codec = null
        runCatching { NativeBridge.stop() }
        runCatching { projection.stop() }
        if (thread.isAlive) thread.quitSafely()
    }

    private fun even(value: Int): Int = if (value % 2 == 0) value else value - 1

    private companion object {
        const val TAG = "OpenIPCPhoneBridge"
    }
}
