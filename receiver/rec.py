#!/usr/bin/env python3
import socket
import subprocess
import sys

PORT = 5000
SAMPLE_RATE = 48000
CHANNELS = 2


def main():
    print("=" * 60)
    print("              PHONE AUDIO RECEIVER")
    print("=" * 60)
    print(f"[PHONE] Listening on UDP port {PORT}")
    print(f"[PHONE] Sample rate : {SAMPLE_RATE} Hz")
    print(f"[PHONE] Channels    : {CHANNELS}")
    print("[PHONE] Format      : s16le")
    print("=" * 60)

    # --------------------------------------------------------
    # UDP socket
    # --------------------------------------------------------
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(
        socket.SOL_SOCKET,
        socket.SO_RCVBUF,
        1024 * 1024
    )
    sock.bind(("0.0.0.0", PORT))
    print("[PHONE] Waiting for PC...")

    # --------------------------------------------------------
    # ffplay: actually plays audio, unlike piping ffmpeg to
    # DEVNULL (which just decodes and discards it).
    # Requires: pkg install ffmpeg ffplay
    # --------------------------------------------------------
    try:
        player = subprocess.Popen(
            [
                "ffplay",
                "-hide_banner",
                "-loglevel", "warning",
                "-nodisp",              # headless: no video window
                "-fflags", "nobuffer",
                "-flags", "low_delay",
                "-f", "s16le",
                "-ar", str(SAMPLE_RATE),
                # NOTE: "-ac" is broken for the raw demuxer on
                # ffplay 7.0+ (FFmpeg trac #11077 - "Option not
                # found"). Use the newer channel-layout option
                # instead; "stereo" == 2 channels.
                "-ch_layout", "stereo" if CHANNELS == 2 else "mono",
                "-i", "pipe:0",
            ],
            stdin=subprocess.PIPE,
            stdout=subprocess.DEVNULL,
            # stderr NOT redirected for now - so ffplay's error
            # messages print straight to this terminal and tell us
            # why it's exiting.
        )
    except FileNotFoundError:
        print("[ERROR] ffplay not found.")
        print("Install it with:")
        print()
        print("pkg install ffmpeg ffplay")
        sock.close()
        sys.exit(1)

    print("[PHONE] ffplay started.")
    print("[PHONE] Waiting for audio...")
    print()

    # --------------------------------------------------------
    # Receive audio
    # --------------------------------------------------------
    connected = False
    try:
        while True:
            data, addr = sock.recvfrom(65535)
            if not data:
                continue
            if not connected:
                print(f"[PHONE] Receiving from {addr[0]}:{addr[1]}")
                connected = True
            try:
                player.stdin.write(data)
                player.stdin.flush()
            except BrokenPipeError:
                print("[PHONE] Audio process closed.")
                break
    except KeyboardInterrupt:
        print("\n[PHONE] Stopping...")
    finally:
        try:
            player.stdin.close()
        except Exception:
            pass
        player.terminate()
        try:
            player.wait(timeout=1)
        except subprocess.TimeoutExpired:
            player.kill()
        sock.close()
        print("[PHONE] Receiver stopped.")


if _name_ == "_main_":
    main()