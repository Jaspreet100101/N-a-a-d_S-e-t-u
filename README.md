# Naad Setu 0.3.0 — first wireless audio bridge

This archive contains the upgraded Arch Linux daemon and Android Studio source project. Keep `linux/`, `android/` and `shared/` together: both builds use `shared/link.hpp`. The old Phase 1 and 2 projects are not needed at runtime. The old Android APK can be updated with the same debug signing key, or uninstalled first if signing differs.

## 1. Arch Linux

Stop any old Phase 1 daemon (Ctrl+C in its terminal; if installed as a user service, `systemctl --user stop naad-setu.service`). No root needed for the daemon.

```sh
sudo pacman -S --needed opus base-devel cmake pkgconf libpipewire
cd linux
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Connect the PC to the phone hotspot, then `ip -4 -br addr` to find the PC's Wi-Fi IPv4 address (not the gateway or phone IP). Example only: 192.168.43.120. Use your actual address:

```sh
./build/naad-setu --listen 192.168.43.120 --meter
```

The daemon prints a newly generated 16-character hexadecimal connection code. Keep it running. You can omit `--listen` to bind all IPv4 interfaces, but binding only the Wi-Fi address is preferable. Allow inbound UDP 5000 from the phone on that interface if you have a firewall. Do not expose this port to the internet. Do not run old/new daemons simultaneously. Do not install the supplied systemd service for wireless use yet; it intentionally starts local-only mode.

## 2. Android

Open the `android/` directory in Android Studio (not the archive root). Keep `shared/` next to it. SDK, NDK, Oboe and Gradle versions are unchanged from Phase 2. First build additionally fetches official Opus 1.5.2 from Xiph with a pinned SHA-256; internet access is required for that download. Use Android Studio's Gradle sync or generate the wrapper with `bash bootstrap-gradle.sh` as before. Run on your phone. The package ID is unchanged (`com.naadsetu.android`), version 0.3.0. With the same debug signing key it updates the existing app.

Open Naad Setu. Enter the **PC's** Wi-Fi IPv4 address and the code printed by the daemon. Press **Connect speaker + microphone** (or use either single direction). Grant microphone permission if requested. The app should say Connected and the daemon should print Phone connected. The app must be running for the session; Stop audio closes both streams. Initial connection is manual; reconnection to the same IP/code is attempted while the service is running.

## 3. Verify and select devices

In a second PC terminal:

```sh
wpctl status
pactl list short sinks
pactl list short sources
```

Speaker: play a WAV file directly to the virtual sink, initially at low phone volume:

```sh
pw-play --target=naad_setu.speaker /path/to/music.wav
```

Mic: stop speaker playback, speak into the phone, record a few seconds (Ctrl+C):

```sh
pw-record --target=naad_setu.microphone --rate=48000 --channels=1 --format=s16 /tmp/naad-phone.wav
```

Then play the recording on your physical PC speaker (ensure the physical sink is selected). Only after both tests, make both default if desired:

```sh
pactl set-default-sink naad_setu.speaker
pactl set-default-source naad_setu.microphone
```

Apps with existing streams may need to select the devices manually or restart the stream. To revert, select your physical speaker and microphone again in sound settings or with `wpctl set-default ID`. Stop Android audio and Ctrl+C the daemon when done.

## 4. What this version does

- Native PipeWire virtual sink and source; Oboe audio callbacks; shared C++20 Opus/UDP engine, no Python or FFmpeg at runtime.
- 48 kHz stereo 128 kbps target (10 ms packets) PC to Android; 48 kHz mono 32 kbps target (20 ms packets) Android to PC, VBR and microphone DTX. Combined nominal payload 160 kbps, IP/UDP/custom headers add around 53 kbps at full packet rate (IPv4), plus control and Wi-Fi overhead.
- Audio only sent when a peer is connected. Phone mic packets only sent when Linux's virtual mic is streaming (including apps that keep it open). Android microphone may still be physically open when enabled in the foreground service. Independent speaker/mic modes.
- Bounded SPSC queues, basic receive prebuffer, silence on underflow, basic packet-loss concealment for gaps up to three packets, stale queue trimming, heartbeat timeout, reconnect, packet statistics. No adaptive jitter buffer, FEC recovery, congestion control, or continuous clock drift correction yet.
- Local diagnostics remain available: Linux `--test-tone --meter` or `--local`; Android test buttons replace the wireless session.

## 5. Important limitations / safety

**This is a local prototype, not the final secure WebRTC implementation.** UDP audio and the connection code are unencrypted and unauthenticated against an observer; the code is a simple session filter, not cryptographic pairing. Use only your own trusted, preferably WPA2/WPA3-protected hotspot with no untrusted participants. No port forwarding, no public Wi-Fi. Echo cancellation is not implemented, so use headphones or low volume during full-duplex calls, and do not monitor the remote microphone into the same remote speaker. Internet bandwidth targets are nominal, not measured. Network/firewall/hotspot routing, Android background operation and actual hardware latency require device testing. Automatic discovery is not yet implemented. This version is IPv4-only. If Android reports an invalid rate, the Oboe streams could not supply the required 48 kHz app-level sample rate; report the error.

## 6. Tests

`bash tests/run-link-test.sh` (from archive root, when no daemon is using UDP 5000) runs real libopus + UDP loopback tests: ring wrap, code rejection, handshake, decoded stereo/mono media, microphone demand, disconnect and reconnect. Local audio unit tests can still be run via CTest and `bash android/tests/run-host-tests.sh`.

Creation-environment validation: shared network tests passed against installed libopus runtime using temporary ABI declarations because development headers were unavailable. The actual Linux and Android builds use official Opus headers. Kotlin standalone JNI interface/validation compiled; full Android SDK/NDK and PipeWire development libraries were not available, so the complete daemon/APK were not compiled here. Hardware and network tests are the next acceptance step.











## ADDITION ___

cmake --build build --parallel

./build/naad-setu

./build/naad-setu --set-password

