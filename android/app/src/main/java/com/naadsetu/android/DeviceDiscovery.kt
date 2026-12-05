package com.naadsetu.android


import android.os.Handler
import android.os.Looper
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.Inet4Address
import java.net.InetSocketAddress

internal data class NaadDevice(
    val name: String,
    val ip: String
) {
    override fun toString(): String = name
}

internal class DeviceDiscovery(
    private val onDeviceFound: (NaadDevice) -> Unit,
    private val onError: (String) -> Unit
) {

    companion object {
        private const val PORT = 5001
        private const val MAGIC = "NAADSETU/1\n"
    }

    private val handler = Handler(Looper.getMainLooper())

    @Volatile
    private var running = false

    @Volatile
    private var socket: DatagramSocket? = null

    fun start() {

        if (running) return

        running = true

        Thread({

            try {

                DatagramSocket(null).use { server ->

                    socket = server

                    if (!running) return@use

                    server.reuseAddress = true

                    server.bind(
                        InetSocketAddress("0.0.0.0", PORT)
                    )

                    val buffer = ByteArray(512)

                    while (running) {

                        val packet = DatagramPacket(
                            buffer,
                            buffer.size
                        )

                        server.receive(packet)

                        if (packet.address !is Inet4Address) {
                            continue
                        }

                        val message = String(
                            packet.data,
                            packet.offset,
                            packet.length,
                            Charsets.UTF_8
                        )

                        if (!message.startsWith(MAGIC)) {
                            continue
                        }

                        val name = message
                            .removePrefix(MAGIC)
                            .filter { !it.isISOControl() }
                            .trim()
                            .take(63)

                        if (name.isEmpty()) continue

                        val ip = packet.address.hostAddress
                            ?: continue

                        val device = NaadDevice(
                            name = name,
                            ip = ip
                        )

                        handler.post {

                            if (running) {
                                onDeviceFound(device)
                            }
                        }
                    }
                }

            } catch (e: Exception) {

                if (running) {

                    handler.post {

                        if (running) {
                            onError(
                                e.message ?: "Discovery failed"
                            )
                        }
                    }
                }

            } finally {

                socket = null
            }

        }, "naad-discovery").start()
    }

    fun stop() {

        running = false

        socket?.close()

        socket = null
    }
}