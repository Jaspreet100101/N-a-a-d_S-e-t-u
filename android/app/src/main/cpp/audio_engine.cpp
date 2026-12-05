#include "audio_engine.hpp"

namespace naad {
oboe::Result Engine::open(bool input, std::shared_ptr<oboe::AudioStream>& stream) {
    oboe::AudioStreamBuilder b;
    b.setDirection(input ? oboe::Direction::Input : oboe::Direction::Output);
    b.setPerformanceMode(oboe::PerformanceMode::LowLatency);
    b.setSharingMode(oboe::SharingMode::Shared); // coexist with Android apps
    b.setFormat(oboe::AudioFormat::I16);
    b.setChannelCount(input ? 1 : 2);
    b.setSampleRate(48000);
    b.setChannelConversionAllowed(true);
    b.setFormatConversionAllowed(true);
    b.setSampleRateConversionQuality(oboe::SampleRateConversionQuality::Medium);
    b.setDataCallback(this);
    b.setErrorCallback(this);
    if (input) b.setInputPreset(oboe::InputPreset::VoiceRecognition);
    else { b.setUsage(oboe::Usage::Media); b.setContentType(oboe::ContentType::Music); }
    auto result = b.openStream(stream);
    if (result != oboe::Result::OK) return result;
    if (stream->getFormat() != oboe::AudioFormat::I16 || stream->getChannelCount() != (input ? 1 : 2)) {
        stream->close(); stream.reset(); return oboe::Result::ErrorInvalidFormat;
    }
    if (!input && stream->getFramesPerBurst() > 0) {
//        (void)stream->setBufferSizeInFrames(2 * stream->getFramesPerBurst());
        (void)stream->setBufferSizeInFrames(
                6 * stream->getFramesPerBurst()
        );
    }
    return result;
}

int Engine::start(int mode, const std::string& host, const std::string& code) {
    std::lock_guard lock(mutex_);
    stopLocked();
    error_.store(0); peak_.store(0); outFrames_.store(0); inFrames_.store(0); tone_.reset();
    if (mode < 1 || mode > 3) return static_cast<int>(oboe::Result::ErrorIllegalArgument);
    network_ = !host.empty();
    if (network_) {
        uint64_t key=0;
        if (!naad::net::parseKey(code,key) || !link_.start(host,key,mode)) {
            network_=false; return static_cast<int>(oboe::Result::ErrorIllegalArgument);
        }
    }
    auto result = oboe::Result::OK;
    if (mode & 2) result = open(true, input_);
    if (result == oboe::Result::OK && (mode & 1)) result = open(false, output_);
    if (result == oboe::Result::OK && network_ && ((input_ && input_->getSampleRate()!=48000) || (output_ && output_->getSampleRate()!=48000))) result=oboe::Result::ErrorInvalidRate;
    if (result == oboe::Result::OK && input_) result = input_->requestStart();
    if (result == oboe::Result::OK && output_) result = output_->requestStart();
    if (result != oboe::Result::OK) {
        stopLocked(); error_.store(static_cast<int>(result)); return static_cast<int>(result);
    }
    mode_.store(mode);
    return 0;
}
void Engine::stopLocked() {
    mode_.store(0);
    // close() synchronizes the stream's audio callbacks before the next start.
    auto close = [](std::shared_ptr<oboe::AudioStream>& s) {
        if (s) { (void)s->requestStop(); (void)s->close(); s.reset(); }
    };
    close(output_); close(input_); link_.stop(); network_=false; peak_.store(0);
}
void Engine::stop() { std::lock_guard lock(mutex_); stopLocked(); }

oboe::DataCallbackResult Engine::onAudioReady(oboe::AudioStream* stream, void* data, int32_t frames) {
    auto* pcm = static_cast<int16_t*>(data);
    const int channels = stream->getChannelCount();
    if (stream->getDirection() == oboe::Direction::Output) {
        if (network_) link_.render(pcm, frames);
        else tone_.render(pcm, frames, channels, stream->getSampleRate());
        outFrames_.fetch_add(static_cast<uint32_t>(frames), std::memory_order_relaxed);
    } else {
        if (network_) link_.capture(pcm, frames);
        const int p = naad::peak(pcm, frames * channels);
        int previous = peak_.load(std::memory_order_relaxed);
        while (p > previous && !peak_.compare_exchange_weak(previous, p, std::memory_order_relaxed)) {}
        inFrames_.fetch_add(static_cast<uint32_t>(frames), std::memory_order_relaxed);
    }
    return oboe::DataCallbackResult::Continue;
}
void Engine::onErrorAfterClose(oboe::AudioStream*, oboe::Result error) {
    // Oboe closes the failed stream. Let the service stop both on its control thread.
    error_.store(static_cast<int>(error));
}
std::array<int64_t, 20> Engine::stats() {
    std::lock_guard lock(mutex_);
    auto props = [](const std::shared_ptr<oboe::AudioStream>& s, int64_t* a) {
        if (!s) return;
        a[0] = s->getSampleRate(); a[1] = s->getChannelCount();
        a[2] = s->getFramesPerBurst(); a[3] = s->getBufferSizeInFrames();
        a[4] = static_cast<int>(s->getAudioApi());
    };
    std::array<int64_t, 20> s{};
    s[0] = mode_.load(); s[1] = error_.load(); s[2] = outFrames_.load(); s[3] = inFrames_.load();
    s[4] = peak_.exchange(0); props(output_, s.data() + 5); props(input_, s.data() + 10);
    s[15]=network_ ? (link_.connected()?2:1) : 0;
    s[16]=link_.sent();s[17]=link_.received();s[18]=link_.lost();s[19]=link_.underruns();
    return s;
}
}
