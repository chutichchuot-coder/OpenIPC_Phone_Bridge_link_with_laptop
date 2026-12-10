package com.openipc.phonebridge

object NativeBridge {
    init {
        System.loadLibrary("bridge-native")
    }

    external fun start(host: String, port: Int): Boolean
    external fun sendAccessUnit(data: ByteArray, offset: Int, length: Int, ptsUs: Long, keyFrame: Boolean): Boolean
    external fun stop()
}
