#!/usr/bin/env python3

import socket
import subprocess
import sys




# ============================================================
# Utilities
# ============================================================

def get_local_ip():
    """Get the LAN IP used by this computer."""

    try:
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

        # Doesn't actually send data.
        # Used to determine the interface/IP used for networking.
        sock.connect(("8.8.8.8", 80))

        ip = sock.getsockname()[0]

        sock.close()

        return ip

    except Exception:
        return "Unable to determine IP"


def get_default_monitor():
    """Get the monitor source of the current default sink."""
    try:
        sink = subprocess.check_output(
            ["pactl", "get-default-sink"],
            text=True
        ).strip()
        return f"{sink}.monitor"
    except Exception:
        return None

def get_default_sink():
    """Get the node name of the current default sink (NOT its .monitor)."""
    try:
        return subprocess.check_output(
            ["pactl", "get-default-sink"],
            text=True
        ).strip()
    except Exception:
        return None

def read_exact(stream, n):
    """
    Read exactly n bytes from a pipe.

    A single stream.read(n) call on an unbuffered pipe can return
    FEWER bytes than requested even when more data is on the way.
    Without this loop, frames randomly come up short and desync
    stereo sample alignment downstream, causing clicks/glitches
    that get worse over time.
    """

    buf = bytearray()

    while len(buf) < n:

        chunk = stream.read(n - len(buf))

        if not chunk:
            # EOF - return whatever we have (may be partial/empty)
            return bytes(buf)

        buf += chunk

    return bytes(buf)








# ============================================================
# Configuration
# ============================================================

HOST = "0.0.0.0"
PORT = 5000


# This is the PipeWire/PulseAudio monitor that we tested
# and confirmed captures SYSTEM AUDIO.
# AUDIO_TARGET = "197"

AUDIO_TARGET = get_default_sink() or "alsa_output.pci-0000_01_00.1.pro-output-3"

SAMPLE_RATE = 48000
CHANNELS = 2
BYTES_PER_SAMPLE = 2  # s16le = 16-bit = 2 bytes

# 5 ms audio packets. 10ms (1920 bytes) exceeds a standard
# 1500-byte MTU once UDP/IP headers are added, which causes
# IP fragmentation and raises packet-loss risk on Wi-Fi.
# 5ms (960 bytes) fits comfortably under one MTU.
FRAME_MS = 5

FRAME_BYTES = (
    SAMPLE_RATE
    * CHANNELS
    * BYTES_PER_SAMPLE
    * FRAME_MS
    // 1000
)



# ============================================================
# Main
# ============================================================

def main():

    local_ip = get_local_ip()

    print("=" * 60)
    print("              PC AUDIO STREAM SERVER")
    print("=" * 60)

    print(f"[PC] Local IP       : {local_ip}")
    print(f"[PC] Port           : {PORT}")
    print(f"[PC] Address        : {local_ip}:{PORT}")
    print()

    print(f"[PC] Audio target   : {AUDIO_TARGET}")
    print(f"[PC] Sample rate    : {SAMPLE_RATE} Hz")
    print(f"[PC] Channels       : {CHANNELS}")
    print(f"[PC] Format         : s16le")
    print(f"[PC] Packet size    : {FRAME_MS} ms ({FRAME_BYTES} bytes)")
    print()

    print("[PC] System audio capture enabled.")
    print("=" * 60)


    # ========================================================
    # UDP socket
    # ========================================================

    sock = socket.socket(
        socket.AF_INET,
        socket.SOCK_DGRAM
    )

    # Large UDP send buffer
    sock.setsockopt(
        socket.SOL_SOCKET,
        socket.SO_SNDBUF,
        1024 * 1024
    )
    # sock.setsockopt(
    #     socket.SOL_SOCKET,
    #     socket.SO_SNDBUF,
    #     64 * 1024
    # )
    # sock.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 64 * 1024)  # much smaller

    # ========================================================
    # Phone IP
    # ========================================================

    # TODO: set this to your phone's actual LAN IP (usually
    # something like 192.168.x.x or 10.x.x.x). 192.0.0.4 is an
    # IANA-reserved placeholder block, not a normal home IP.
    PHONE_IP = "192.0.0.4"

    phone_addr = (
        PHONE_IP,
        PORT
    )

    print(f"[PC] Phone IP      : {PHONE_IP}")
    print(f"[PC] Streaming to   : {PHONE_IP}:{PORT}")
    print()


    # ========================================================
    # Start PipeWire capture
    # ========================================================

    print("[PC] Starting PipeWire capture...")

    try:

        capture = subprocess.Popen(
            [
                "pw-record",
                "--target", AUDIO_TARGET,
                "-P", "{ stream.capture.sink=true }", 
                "--format", "s16",
                "--rate", str(SAMPLE_RATE),
                "--channels", str(CHANNELS),
                "--latency", f"{FRAME_MS}ms",
                "--raw",

                # Raw PCM to stdout
                "-"
            ],

            stdout=subprocess.PIPE,

            # Don't let PipeWire error messages interfere
            # with our Python output.
            stderr=subprocess.DEVNULL,

            # Prevent Python buffering
            bufsize=0
        )

    except FileNotFoundError:

        print("[ERROR] pw-record is not installed.")

        print()
        print("Install it with:")
        print("  sudo pacman -S pipewire")

        sock.close()

        sys.exit(1)


    print("[PC] PipeWire capture started.")
    print("[PC] Streaming system audio...")
    print("[PC] Press Ctrl+C to stop.")
    print()


    # ========================================================
    # Stream PCM → UDP
    # ========================================================

    packets = 0

    try:

        while True:

            # Read exactly one frame's worth of PCM, no short reads
            data = read_exact(capture.stdout, FRAME_BYTES)

            if not data or len(data) < FRAME_BYTES:

                print("[PC] PipeWire stopped sending audio.")

                break


            # Send PCM packet to phone
            sock.sendto(
                data,
                phone_addr
            )

            packets += 1

            # Print status occasionally
            if packets % 100 == 0:

                print(
                    f"\r[PC] Packets sent: {packets}",
                    end="",
                    flush=True
                )


    except KeyboardInterrupt:

        print("\n\n[PC] Stopping...")


    except OSError as e:

        print(f"\n[PC] Network error: {e}")


    finally:

        print()

        # Stop PipeWire capture
        capture.terminate()

        try:

            capture.wait(
                timeout=1
            )

        except subprocess.TimeoutExpired:

            capture.kill()


        # Close UDP socket
        sock.close()

        print("[PC] Server stopped.")


# ============================================================
# Entry point
# ============================================================

if __name__ == "__main__":
    main()









# #!/usr/bin/env python3

# import socket
# import subprocess
# import sys


# # ============================================================
# # Configuration
# # ============================================================

# HOST = "0.0.0.0"
# PORT = 5000

# # This is the PipeWire/PulseAudio monitor that we tested
# # and confirmed captures SYSTEM AUDIO.
# AUDIO_TARGET = "197"

# SAMPLE_RATE = 48000
# CHANNELS = 2
# BYTES_PER_SAMPLE = 2  # s16le = 16-bit = 2 bytes

# # 10 ms audio packets = low latency
# FRAME_MS = 10

# FRAME_BYTES = (
#     SAMPLE_RATE
#     * CHANNELS
#     * BYTES_PER_SAMPLE
#     * FRAME_MS
#     // 1000
# )


# # ============================================================
# # Utilities
# # ============================================================

# def get_local_ip():
#     """Get the LAN IP used by this computer."""

#     try:
#         sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

#         # Doesn't actually send data.
#         # Used to determine the interface/IP used for networking.
#         sock.connect(("8.8.8.8", 80))

#         ip = sock.getsockname()[0]

#         sock.close()

#         return ip

#     except Exception:
#         return "Unable to determine IP"


# # ============================================================
# # Main
# # ============================================================

# def main():

#     local_ip = get_local_ip()

#     print("=" * 60)
#     print("              PC AUDIO STREAM SERVER")
#     print("=" * 60)

#     print(f"[PC] Local IP       : {local_ip}")
#     print(f"[PC] Port           : {PORT}")
#     print(f"[PC] Address        : {local_ip}:{PORT}")
#     print()

#     print(f"[PC] Audio target   : {AUDIO_TARGET}")
#     print(f"[PC] Sample rate    : {SAMPLE_RATE} Hz")
#     print(f"[PC] Channels       : {CHANNELS}")
#     print(f"[PC] Format         : s16le")
#     print(f"[PC] Packet size    : {FRAME_MS} ms")
#     print()

#     print("[PC] System audio capture enabled.")
#     print("=" * 60)


#     # ========================================================
#     # UDP socket
#     # ========================================================

#     sock = socket.socket(
#         socket.AF_INET,
#         socket.SOCK_DGRAM
#     )

#     # Large UDP send buffer
#     sock.setsockopt(
#         socket.SOL_SOCKET,
#         socket.SO_SNDBUF,
#         1024 * 1024
#     )


#     # ========================================================
#     # Phone IP
#     # ========================================================

#     PHONE_IP = "192.0.0.4"

#     phone_addr = (
#         PHONE_IP,
#         PORT
#     )

#     print(f"[PC] Phone IP      : {PHONE_IP}")
#     print(f"[PC] Streaming to   : {PHONE_IP}:{PORT}")
#     print()


#     # ========================================================
#     # Start PipeWire capture
#     # ========================================================

#     print("[PC] Starting PipeWire capture...")

#     try:

#         capture = subprocess.Popen(
#             [
#                 "pw-record",

#                 # IMPORTANT:
#                 # 197 is the monitor that we tested manually
#                 # and confirmed captures SYSTEM AUDIO.
#                 "--target", AUDIO_TARGET,

#                 # Audio format
#                 "--format", "s16",

#                 # Sample rate
#                 "--rate", str(SAMPLE_RATE),

#                 # Stereo
#                 "--channels", str(CHANNELS),

#                 # Low capture latency
#                 "--latency", f"{FRAME_MS}ms",

#                 # Raw PCM to stdout
#                 "-"
#             ],

#             stdout=subprocess.PIPE,

#             # Don't let PipeWire error messages interfere
#             # with our Python output.
#             stderr=subprocess.DEVNULL,

#             # Prevent Python buffering
#             bufsize=0
#         )

#     except FileNotFoundError:

#         print("[ERROR] pw-record is not installed.")

#         print()
#         print("Install it with:")
#         print("  sudo pacman -S pipewire")

#         sock.close()

#         sys.exit(1)


#     print("[PC] PipeWire capture started.")
#     print("[PC] Streaming system audio...")
#     print("[PC] Press Ctrl+C to stop.")
#     print()


#     # ========================================================
#     # Stream PCM → UDP
#     # ========================================================

#     packets = 0

#     try:

#         while True:

#             # Read exactly one 10 ms audio frame
#             data = capture.stdout.read(FRAME_BYTES)

#             if not data:

#                 print("[PC] PipeWire stopped sending audio.")

#                 break


#             # Send PCM packet to phone
#             sock.sendto(
#                 data,
#                 phone_addr
#             )

#             packets += 1

#             # Print status occasionally
#             if packets % 100 == 0:

#                 print(
#                     f"\r[PC] Packets sent: {packets}",
#                     end="",
#                     flush=True
#                 )


#     except KeyboardInterrupt:

#         print("\n\n[PC] Stopping...")


#     except OSError as e:

#         print(f"\n[PC] Network error: {e}")


#     finally:

#         print()

#         # Stop PipeWire capture
#         capture.terminate()

#         try:

#             capture.wait(
#                 timeout=1
#             )

#         except subprocess.TimeoutExpired:

#             capture.kill()


#         # Close UDP socket
#         sock.close()

#         print("[PC] Server stopped.")


# # ============================================================
# # Entry point
# # ============================================================

# if __name__ == "__main__":
#     main()






# # #!/usr/bin/env python3

# # import socket
# # import subprocess
# # import sys


# # # ============================================================
# # # Configuration
# # # ============================================================

# # HOST = "0.0.0.0"
# # PORT = 5000

# # SAMPLE_RATE = 48000
# # CHANNELS = 2
# # BYTES_PER_SAMPLE = 2  # s16le = 16-bit = 2 bytes

# # # 10 ms of audio per UDP packet
# # FRAME_MS = 10
# # FRAME_BYTES = (
# #     SAMPLE_RATE
# #     * CHANNELS
# #     * BYTES_PER_SAMPLE
# #     * FRAME_MS
# #     // 1000
# # )


# # # ============================================================
# # # Utilities
# # # ============================================================

# # def get_local_ip():
# #     """Get the LAN IP used by this computer."""
# #     try:
# #         sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
# #         sock.connect(("8.8.8.8", 80))
# #         ip = sock.getsockname()[0]
# #         sock.close()
# #         return ip

# #     except Exception:
# #         return "Unable to determine IP"


# # def get_default_sink():
# #     """Get PipeWire/PulseAudio default output device."""
# #     try:
# #         result = subprocess.run(
# #             ["pactl", "get-default-sink"],
# #             capture_output=True,
# #             text=True,
# #             check=True
# #         )

# #         sink = result.stdout.strip()

# #         if not sink:
# #             raise RuntimeError("No default sink found")

# #         return sink

# #     except FileNotFoundError:
# #         print("[ERROR] pactl is not installed.")
# #         print("[ERROR] Install pipewire-pulse / libpulse tools.")
# #         sys.exit(1)

# #     except subprocess.CalledProcessError:
# #         print("[ERROR] Could not determine default audio sink.")
# #         sys.exit(1)


# # # ============================================================
# # # Main
# # # ============================================================

# # def main():

# #     local_ip = get_local_ip()
# #     sink = get_default_sink()

# #     # PipeWire/PulseAudio exposes the output stream as a monitor source.
# #     monitor = f"{sink}.monitor"

# #     print("=" * 60)
# #     print("              PC AUDIO STREAM SERVER")
# #     print("=" * 60)

# #     print(f"[PC] Local IP       : {local_ip}")
# #     print(f"[PC] Port           : {PORT}")
# #     print(f"[PC] Address        : {local_ip}:{PORT}")
# #     print()
# #     print(f"[PC] Default sink   : {sink}")
# #     print(f"[PC] Audio monitor  : {monitor}")
# #     print()
# #     print(f"[PC] Sample rate    : {SAMPLE_RATE} Hz")
# #     print(f"[PC] Channels       : {CHANNELS}")
# #     print(f"[PC] Format         : s16le")
# #     print(f"[PC] Packet size    : {FRAME_MS} ms")
# #     print("=" * 60)

# #     print("[PC] Starting audio capture...")
# #     print("[PC] Waiting for phone...")

# #     # --------------------------------------------------------
# #     # UDP socket
# #     # --------------------------------------------------------

# #     sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

# #     # Increase send buffer
# #     sock.setsockopt(
# #         socket.SOL_SOCKET,
# #         socket.SO_SNDBUF,
# #         1024 * 1024
# #     )

# #     # We don't know the phone IP yet.
# #     phone_addr = None

# #     # --------------------------------------------------------
# #     # PipeWire capture
# #     # --------------------------------------------------------

# #     try:

# #         capture = subprocess.Popen(
# #             [
# #                 "pw-record",

# #                 # Capture from the monitor of the default sink
# #                 "--target", monitor,

# #                 # Audio format
# #                 "--format", "s16",
# #                 "--rate", str(SAMPLE_RATE),
# #                 "--channels", str(CHANNELS),

# #                 # Lower PipeWire capture latency
# #                 "--latency", f"{FRAME_MS}ms",

# #                 # Raw PCM to stdout
# #                 "-"
# #             ],
# #             stdout=subprocess.PIPE,
# #             stderr=subprocess.PIPE
# #         )

# #     except FileNotFoundError:
# #         print("[ERROR] pw-record is not installed.")
# #         sys.exit(1)

# #     print("[PC] Capture started.")
# #     print("[PC] Run the phone receiver now.")

# #     # --------------------------------------------------------
# #     # For this version we use a fixed phone IP.
# #     # Change this to the phone's IP once known.
# #     # --------------------------------------------------------

# #     # PHONE_IP = input(
# #     #     "[PC] Enter phone IP (example 192.168.1.20): "
# #     # ).strip()

# #     PHONE_IP = "192.0.0.4"


# #     if not PHONE_IP:
# #         print("[ERROR] Phone IP cannot be empty.")
# #         capture.terminate()
# #         sys.exit(1)

# #     phone_addr = (PHONE_IP, PORT)

# #     print(f"[PC] Streaming to {PHONE_IP}:{PORT}")
# #     print("[PC] Press Ctrl+C to stop.")
# #     print()

# #     # --------------------------------------------------------
# #     # Stream raw PCM
# #     # --------------------------------------------------------

# #     try:

# #         while True:

# #             data = capture.stdout.read(FRAME_BYTES)

# #             if not data:
# #                 print("[PC] Audio capture ended.")
# #                 break

# #             # Send one 10 ms audio packet
# #             sock.sendto(data, phone_addr)

# #     except KeyboardInterrupt:

# #         print("\n[PC] Stopping...")

# #     except OSError as e:

# #         print(f"[PC] Network error: {e}")

# #     finally:

# #         capture.terminate()

# #         try:
# #             capture.wait(timeout=1)
# #         except subprocess.TimeoutExpired:
# #             capture.kill()

# #         sock.close()

# #         print("[PC] Server stopped.")


# # if __name__ == "__main__":
# #     main()









# # # import socket
# # # import subprocess
# # # import sys

# # # HOST = "0.0.0.0"
# # # PORT = 5000

# # # SAMPLE_RATE = 48000
# # # CHANNELS = 2
# # # BITRATE = "128k"


# # # def get_local_ip():
# # #     """Get the local IP address used for the current network connection."""
# # #     try:
# # #         sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
# # #         sock.connect(("8.8.8.8", 80))
# # #         ip = sock.getsockname()[0]
# # #         sock.close()
# # #         return ip
# # #     except Exception:
# # #         return "Unable to determine IP"


# # # def main():
# # #     local_ip = get_local_ip()

# # #     print("=" * 50)
# # #     print("       PC AUDIO STREAM SERVER")
# # #     print("=" * 50)
# # #     print(f"[PC] Local IP : {local_ip}")
# # #     print(f"[PC] Port     : {PORT}")
# # #     print(f"[PC] Address  : {local_ip}:{PORT}")
# # #     print("=" * 50)

# # #     print("[PC] Starting audio server...")
# # #     print("[PC] Waiting for phone...")

# # #     server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
# # #     server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
# # #     server.bind((HOST, PORT))
# # #     server.listen(1)

# # #     conn, addr = server.accept()

# # #     print(f"[PC] Phone connected: {addr[0]}:{addr[1]}")

# # #     ffmpeg = subprocess.Popen(
# # #         [
# # #             "pw-record",
# # #             "--rate", str(SAMPLE_RATE),
# # #             "--channels", str(CHANNELS),
# # #             "--format", "s16",
# # #             "-"
# # #         ],
# # #         stdout=subprocess.PIPE,
# # #         stderr=subprocess.DEVNULL
# # #     )

# # #     encoder = subprocess.Popen(
# # #         [
# # #             "ffmpeg",
# # #             "-hide_banner",
# # #             "-loglevel", "error",

# # #             "-f", "s16le",
# # #             "-ar", str(SAMPLE_RATE),
# # #             "-ac", str(CHANNELS),

# # #             "-i", "pipe:0",

# # #             "-c:a", "libopus",
# # #             "-b:a", BITRATE,

# # #             "-f", "ogg",
# # #             "pipe:1"
# # #         ],
# # #         stdin=ffmpeg.stdout,
# # #         stdout=subprocess.PIPE
# # #     )

# # #     try:
# # #         while True:
# # #             data = encoder.stdout.read(4096)

# # #             if not data:
# # #                 break

# # #             conn.sendall(data)

# # #     except (BrokenPipeError, ConnectionResetError):
# # #         print("[PC] Phone disconnected.")

# # #     except KeyboardInterrupt:
# # #         print("\n[PC] Stopping...")

# # #     finally:
# # #         ffmpeg.terminate()
# # #         encoder.terminate()
# # #         conn.close()
# # #         server.close()


# # # if __name__ == "__main__":
# # #     main()








# # # # #!/usr/bin/env python3

# # # # import socket
# # # # import subprocess
# # # # import sys

# # # # HOST = "0.0.0.0"
# # # # PORT = 5000

# # # # SAMPLE_RATE = 48000
# # # # CHANNELS = 2
# # # # BITRATE = "128k"


# # # # def main():
# # # #     print(f"[PC] Starting audio server on port {PORT}")
# # # #     print("[PC] Waiting for phone...")

# # # #     server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
# # # #     server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
# # # #     server.bind((HOST, PORT))
# # # #     server.listen(1)

# # # #     conn, addr = server.accept()

# # # #     print(f"[PC] Phone connected: {addr[0]}:{addr[1]}")

# # # #     ffmpeg = subprocess.Popen(
# # # #         [
# # # #             "pw-record",
# # # #             "--rate", str(SAMPLE_RATE),
# # # #             "--channels", str(CHANNELS),
# # # #             "--format", "s16",
# # # #             "-"
# # # #         ],
# # # #         stdout=subprocess.PIPE,
# # # #         stderr=subprocess.DEVNULL
# # # #     )

# # # #     encoder = subprocess.Popen(
# # # #         [
# # # #             "ffmpeg",
# # # #             "-hide_banner",
# # # #             "-loglevel", "error",

# # # #             "-f", "s16le",
# # # #             "-ar", str(SAMPLE_RATE),
# # # #             "-ac", str(CHANNELS),

# # # #             "-i", "pipe:0",

# # # #             "-c:a", "libopus",
# # # #             "-b:a", BITRATE,

# # # #             "-f", "ogg",
# # # #             "pipe:1"
# # # #         ],
# # # #         stdin=ffmpeg.stdout,
# # # #         stdout=subprocess.PIPE
# # # #     )

# # # #     try:
# # # #         while True:
# # # #             data = encoder.stdout.read(4096)

# # # #             if not data:
# # # #                 break

# # # #             conn.sendall(data)

# # # #     except (BrokenPipeError, ConnectionResetError):
# # # #         print("[PC] Phone disconnected.")

# # # #     except KeyboardInterrupt:
# # # #         print("\n[PC] Stopping...")

# # # #     finally:
# # # #         ffmpeg.terminate()
# # # #         encoder.terminate()
# # # #         conn.close()
# # # #         server.close()


# # # # if __name__ == "__main__":
# # # #     main()