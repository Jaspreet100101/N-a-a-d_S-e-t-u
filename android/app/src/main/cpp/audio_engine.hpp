#pragma once
#include <oboe/Oboe.h>
#include <atomic>
#include <array>
#include <memory>
#include <mutex>
#include <cstdint>
#include "audio_signal.hpp"
#include "link.hpp"

namespace naad {
// Mode bits: 1=playback, 2=capture. Callbacks never take the control mutex.
class Engine final : public oboe::AudioStreamDataCallback, public oboe::AudioStreamErrorCallback {
public:
    int start(int mode, const std::string& host = {}, const std::string& code = {});
    void stop();
    std::array<int64_t, 20> stats();
    oboe::DataCallbackResult onAudioReady(oboe::AudioStream*, void*, int32_t) override;
    void onErrorAfterClose(oboe::AudioStream*, oboe::Result) override;
private:
    std::mutex mutex_;
    std::shared_ptr<oboe::AudioStream> output_, input_;
    std::atomic<int> mode_{0}, error_{0}, peak_{0};
    std::atomic<uint32_t> outFrames_{0}, inFrames_{0};
    Tone tone_;
    naad::net::Link<false> link_;
    bool network_ = false; // written only when callbacks are stopped
    oboe::Result open(bool input, std::shared_ptr<oboe::AudioStream>& stream);
    void stopLocked();
};
}
