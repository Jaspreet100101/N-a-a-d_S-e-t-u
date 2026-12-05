#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <spa/pod/builder.h>
#include "audio.hpp"
#include "link.hpp"
// #include <random>
#include <string>

#include <atomic>
#include <bit>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <ctime>






#include "settings.hpp"
#include <iostream>


static_assert(std::endian::native == std::endian::little);
static_assert(std::atomic<unsigned>::is_always_lock_free);
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

namespace {
struct Engine;
struct Endpoint {
    Engine* engine;
    bool speaker;
    pw_stream* stream = nullptr;
    spa_hook listener{};
    std::atomic<std::uint64_t> frames{0};
    std::atomic<unsigned> peak{0};
    const char* name() const noexcept { return speaker ? "naad_setu.speaker" : "naad_setu.microphone"; }
    const char* label() const noexcept { return speaker ? "Naad Setu Speaker" : "Naad Setu Microphone"; }
};

struct Engine {
    explicit Engine(bool test) : mic_signal(test), speaker{this, true}, mic{this, false} {}
    naad::TestMicrophone mic_signal;
    naad::net::Link<true> link;
    std::string discovery_ip = "0.0.0.0";



    bool network = false;
    bool was_connected = false;
    Endpoint speaker;
    Endpoint mic;
    pw_main_loop* loop = nullptr;
    pw_context* context = nullptr;
    pw_core* core = nullptr;
    spa_hook core_listener{};
    spa_source* timer = nullptr;
    spa_source* sigint = nullptr;
    spa_source* sigterm = nullptr;
    bool failed = false;
    bool shutting_down = false;

    void stop(bool error = false) noexcept {
        failed = failed || error;
        if (loop) pw_main_loop_quit(loop);
    }
    ~Engine() {
        shutting_down = true;
        for (auto* e : {&speaker, &mic}) {
            if (e->stream) {
                spa_hook_remove(&e->listener);
                pw_stream_destroy(e->stream);
            }
        }
        if (core) {
            spa_hook_remove(&core_listener);
            pw_core_disconnect(core);
        }
        if (context) pw_context_destroy(context);
        if (loop) {
            auto* l = pw_main_loop_get_loop(loop);
            for (auto* s : {timer, sigint, sigterm}) if (s) pw_loop_destroy_source(l, s);
            pw_main_loop_destroy(loop);
        }
    }
};

void process(void* userdata) noexcept {
    auto& e = *static_cast<Endpoint*>(userdata);
    auto* b = pw_stream_dequeue_buffer(e.stream);
    if (!b) return;
    auto* buf = b->buffer;
    if (buf && buf->n_datas == 1) {
        auto& d = buf->datas[0];
        if (d.data && d.chunk && d.maxsize) {
            if (e.speaker) {
                constexpr auto stride = naad::speaker_channels * naad::sample_bytes;
                const auto offset = d.chunk->offset % d.maxsize;
                const auto size = std::min(d.chunk->size, d.maxsize);
                const auto bytes = std::min<std::size_t>(size, d.maxsize - offset);
                const auto aligned = bytes - bytes % stride;
                // Negotiated raw PCM normally has contiguous, frame-aligned chunks.
                // Ignore malformed / wrapped partial frames rather than reading past the buffer.
                if (!(d.chunk->flags & SPA_CHUNK_FLAG_CORRUPTED) && offset % stride == 0) {
                    const auto* p = static_cast<const std::byte*>(d.data) + offset;
                    const auto peak = naad::peak(p, aligned);
                    e.frames.fetch_add(aligned / stride, std::memory_order_relaxed);
                    auto prev = e.peak.load(std::memory_order_relaxed);
                    while (prev < peak && !e.peak.compare_exchange_weak(prev, peak, std::memory_order_relaxed)) {}
                    if (e.engine->network) e.engine->link.capture(p, aligned / stride);
                }
            } else {
                constexpr auto stride = naad::mic_channels * naad::sample_bytes;
                auto frames = static_cast<std::size_t>(d.maxsize / stride);
                if (b->requested) frames = std::min<std::size_t>(frames, b->requested);
                if (e.engine->network) e.engine->link.render(d.data, frames);
                else e.engine->mic_signal.fill(d.data, frames);
                d.chunk->offset = 0;
                d.chunk->stride = stride;
                d.chunk->size = frames * stride;
                d.chunk->flags = 0;
                b->size = frames;
                e.frames.fetch_add(frames, std::memory_order_relaxed);
            }
        } else if (!e.speaker && d.chunk) {
            d.chunk->offset = 0;
            d.chunk->size = 0;
            b->size = 0;
        }
    }
    pw_stream_queue_buffer(e.stream, b);
}

void state_changed(void* data, pw_stream_state, pw_stream_state state, const char* error) {
    auto& e = *static_cast<Endpoint*>(data);
    std::fprintf(stderr, "[%s] %s%s%s\n", e.label(), pw_stream_state_as_string(state), error ? ": " : "", error ? error : "");
    if (!e.speaker) e.engine->link.setReceiveActive(state == PW_STREAM_STATE_STREAMING);
    if (!e.engine->shutting_down && state == PW_STREAM_STATE_ERROR) e.engine->stop(true);
}

const pw_stream_events stream_events = [] {
    pw_stream_events e{};
    e.version = PW_VERSION_STREAM_EVENTS;
    e.state_changed = state_changed;
    e.process = process;
    return e;
}();

void core_error(void* data, uint32_t id, int, int res, const char* message) {
    auto& e = *static_cast<Engine*>(data);
    std::fprintf(stderr, "[PipeWire] %s (%d)\n", message ? message : "error", res);
    if (id == PW_ID_CORE || res == -EPIPE) e.stop(true);
}
const pw_core_events core_events = [] {
    pw_core_events e{};
    e.version = PW_VERSION_CORE_EVENTS;
    e.error = core_error;
    return e;
}();

bool create_endpoint(Endpoint& e) {
    auto* props = pw_properties_new(
        PW_KEY_NODE_NAME, e.name(),
        PW_KEY_NODE_DESCRIPTION, e.label(),
        PW_KEY_NODE_NICK, e.label(),
        PW_KEY_MEDIA_CLASS, e.speaker ? "Audio/Sink" : "Audio/Source",
        PW_KEY_MEDIA_TYPE, "Audio",
        PW_KEY_MEDIA_CATEGORY, e.speaker ? "Playback" : "Capture",
        PW_KEY_NODE_VIRTUAL, "true",
        "node.want-driver", "true",
        "priority.session", "1",
        PW_KEY_NODE_LATENCY, "480/48000",
        "audio.channels", e.speaker ? "2" : "1",
        "audio.position", e.speaker ? "[ FL FR ]" : "[ MONO ]",
        nullptr);
    if (!props) return false;
    e.stream = pw_stream_new(e.engine->core, e.label(), props);
    if (!e.stream) return false;
    pw_stream_add_listener(e.stream, &e.listener, &stream_events, &e);
    spa_audio_info_raw format{};
    format.format = SPA_AUDIO_FORMAT_S16_LE;
    format.rate = naad::rate;
    format.channels = e.speaker ? naad::speaker_channels : naad::mic_channels;
    format.position[0] = e.speaker ? SPA_AUDIO_CHANNEL_FL : SPA_AUDIO_CHANNEL_MONO;
    if (e.speaker) format.position[1] = SPA_AUDIO_CHANNEL_FR;
    alignas(8) std::uint8_t storage[1024];
    spa_pod_builder builder = SPA_POD_BUILDER_INIT(storage, sizeof(storage));
    const spa_pod* params[] = {spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &format)};
    if (!params[0]) return false;
    const auto flags = static_cast<pw_stream_flags>(PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS);
    const int result = pw_stream_connect(e.stream, e.speaker ? PW_DIRECTION_INPUT : PW_DIRECTION_OUTPUT,
        PW_ID_ANY, flags, params, 1);
    if (result < 0) std::fprintf(stderr, "Cannot connect %s: %s\n", e.label(), std::strerror(-result));
    return result >= 0;
}

void on_signal(void* data, int) { static_cast<Engine*>(data)->stop(); }

// void on_timer(void* data, uint64_t) {
//     auto& e = *static_cast<Engine*>(data);
//     if (e.network) {

void on_timer(void* data, uint64_t) {

    auto& e = *static_cast<Engine*>(data);

    if (e.network) {

        naad::setup::announce(e.discovery_ip);
        bool connected = e.link.connected();
        if (connected != e.was_connected) {
            std::fprintf(stderr, "[Network] Phone %s\n", connected ? "connected" : "disconnected");
            e.was_connected = connected;
        }
        if (connected) std::fprintf(stderr, "[Network] sent=%u received=%u missing=%u underruns=%u\n", e.link.sent(), e.link.received(), e.link.lost(), e.link.underruns());
    }
    auto p = e.speaker.peak.exchange(0, std::memory_order_relaxed);
    auto out = e.speaker.frames.load(std::memory_order_relaxed);
    auto in = e.mic.frames.load(std::memory_order_relaxed);
    if (out || in) std::fprintf(stderr, "[Audio] speaker frames=%llu | peak=%u%% | microphone frames=%llu\n",
        static_cast<unsigned long long>(out), p * 100 / 32768, static_cast<unsigned long long>(in));
}

int run(bool tone, bool meter, bool local, const std::string& ip, uint64_t key) {
    // Engine e(tone);
    // e.network = !local;
    Engine e(tone);
    e.network = !local;
    e.discovery_ip = ip;

    e.loop = pw_main_loop_new(nullptr);
    if (!e.loop) return 1;
    auto* l = pw_main_loop_get_loop(e.loop);
    e.sigint = pw_loop_add_signal(l, SIGINT, on_signal, &e);
    e.sigterm = pw_loop_add_signal(l, SIGTERM, on_signal, &e);
    if (!e.sigint || !e.sigterm) return 1;
    e.context = pw_context_new(l, nullptr, 0);
    if (!e.context) return 1;
    e.core = pw_context_connect(e.context, nullptr, 0);
    if (!e.core) { std::fprintf(stderr, "Could not connect to the user PipeWire session. Run without sudo.\n"); return 1; }
    pw_core_add_listener(e.core, &e.core_listener, &core_events, &e);
    if (!create_endpoint(e.speaker) || !create_endpoint(e.mic)) return 1;
    if (e.network && !e.link.start(ip, key)) { std::fprintf(stderr, "Could not start UDP/Opus listener on %s:5000 (check IP and port).\n", ip.c_str()); return 1; }
    if (meter || e.network) {
        e.timer = pw_loop_add_timer(l, on_timer, &e);
        timespec interval{1, 0};
        if (!e.timer || pw_loop_update_timer(l, e.timer, &interval, &interval, false) < 0) return 1;
    }

    // if (e.network) {
    //     std::fprintf(stderr, "Naad Setu Phase 3 | UDP %s:5000 | Opus stereo + mono\n", ip.c_str());
    //     std::fprintf(stderr, "Connection code: %016llx\n", static_cast<unsigned long long>(key));
    //     std::fprintf(stderr, "Enter the PC IPv4 address and code on Android. Trusted LAN only: media is NOT encrypted. Ctrl+C to stop.\n");
    
    
    // } 
    if (e.network) {

    std::fprintf(stderr,
        "\nNaad Setu v0.3.2\n"
        "==============================\n"
        "Audio transport : Opus / UDP\n"
        "Audio port      : 5000\n"
        "Discovery port  : 5001\n"
        "Listen address  : %s\n"
        "Authentication  : Permanent password\n"
        "Discovery       : Enabled\n"
        "==============================\n"
        "Waiting for Android...\n\n",
        ip.c_str()
    );
}
    else std::fprintf(stderr, "Naad Setu local diagnostic | mic: %s\n", tone ? "400 Hz test tone" : "silence");
    if (!e.failed && pw_main_loop_run(e.loop) < 0) e.failed = true;
    return e.failed ? 1 : 0;
}
}

// int main(int argc, char** argv) {
//     bool tone = false, meter = false, local = false;
//     std::string ip = "0.0.0.0";
//     uint64_t key = 0;
//     for (int i = 1; i < argc; ++i) {
//         std::string_view arg(argv[i]);
//         if (arg == "--test-tone") { tone = true; local = true; }
//         else if (arg == "--local") local = true;
//         else if (arg == "--listen" && i+1 < argc) ip = argv[++i];
//         else if (arg == "--code" && i+1 < argc) { if (!naad::net::parseKey(argv[++i], key)) { std::fprintf(stderr,"Code must be 16 nonzero hexadecimal digits.\n"); return 2; } }
//         else if (arg == "--meter") meter = true;
//         else if (arg == "--help") {
//             std::puts("Usage: naad-setu [--listen IPv4] [--code 16-hex-digits] [--meter] [--local | --test-tone]");
//             return 0;
//         } else { std::fprintf(stderr, "Unknown option: %s\n", argv[i]); return 2; }
//     }
//     if (!local && !key) { std::random_device rd; do {key = (static_cast<uint64_t>(rd()) << 32) | rd();} while (!key); }
//     pw_init(nullptr, nullptr);
//     const int result = run(tone, meter, local, ip, key);
//     pw_deinit();
//     return result;
// }


int main(int argc, char** argv) {

    bool tone = false;
    bool meter = false;
    bool local = false;

    std::string ip = "0.0.0.0";

    // ========================================================
    // Password configuration
    // ========================================================

    if (argc >= 2 &&
        std::string_view(argv[1]) == "--set-password") {

        try {

            std::string password;

            if (argc == 3) {

                password = argv[2];

            } else if (argc == 2) {

                std::cout << "Enter new password (4-8 digits): ";
                std::getline(std::cin, password);

            } else {

                std::fprintf(stderr,
                    "Usage: naad-setu --set-password [PASSWORD]\n");

                return 2;
            }

            naad::setup::savePassword(password);

            std::puts("Password updated successfully.");
            std::puts("Restart Naad Setu to apply it.");

            return 0;

        } catch (const std::exception& error) {

            std::fprintf(
                stderr,
                "%s\n",
                error.what()
            );

            return 1;
        }
    }

    // ========================================================
    // Command-line options
    // ========================================================

    for (int i = 1; i < argc; ++i) {

        std::string_view arg(argv[i]);

        if (arg == "--test-tone") {

            tone = true;
            local = true;

        } else if (arg == "--local") {

            local = true;

        } else if (arg == "--listen" && i + 1 < argc) {

            ip = argv[++i];

        } else if (arg == "--meter") {

            meter = true;

        } else if (arg == "--help") {

            std::puts(
                "Naad Setu v0.3.2\n\n"
                "Usage:\n"
                "  naad-setu\n"
                "  naad-setu --meter\n"
                "  naad-setu --listen IPv4\n"
                "  naad-setu --set-password [PASSWORD]\n"
                "  naad-setu --local\n"
                "  naad-setu --test-tone\n"
            );

            return 0;

        } else {

            std::fprintf(
                stderr,
                "Unknown option: %s\n",
                argv[i]
            );

            return 2;
        }
    }

    // ========================================================
    // Load permanent password
    // ========================================================

    uint64_t key = 0;

    try {

        if (!local) {

            auto password = naad::setup::loadPassword();

            key = naad::setup::passwordKey(password);
        }

    } catch (const std::exception& error) {

        std::fprintf(
            stderr,
            "%s\n",
            error.what()
        );

        return 1;
    }

    // ========================================================
    // Start PipeWire engine
    // ========================================================

    pw_init(nullptr, nullptr);

    const int result = run(
        tone,
        meter,
        local,
        ip,
        key
    );

    pw_deinit();

    return result;
}