#include "call/mediabridge.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "sup_core.h"

namespace sup::call {

namespace {

using wa::voip::kAudioFrameSamples;

class RingSource : public wa::voip::AudioSource {
public:
    explicit RingSource(std::shared_ptr<AudioRing> ring) : ring_(std::move(ring)) {}
    bool read(std::span<float, kAudioFrameSamples> out) override
    {
        if (!ring_->pop(pcm_)) {
            std::fill(out.begin(), out.end(), 0.0f);
            return true;
        }
        for (size_t i = 0; i < kAudioFrameSamples; ++i) out[i] = pcm_[i] / 32768.0f;
        return true;
    }

private:
    std::shared_ptr<AudioRing> ring_;
    int16_t pcm_[kAudioFrameSamples];
};

class CallbackSink : public wa::voip::AudioSink {
public:
    CallbackSink(std::string callId, MediaFn fn) : callId_(std::move(callId)), fn_(std::move(fn)) {}
    void write(std::span<const float, kAudioFrameSamples> pcm) override
    {
        for (size_t i = 0; i < kAudioFrameSamples; ++i)
            pcm_[i] = static_cast<int16_t>(std::lround(std::clamp(pcm[i], -1.0f, 1.0f) * 32767.0f));
        fn_(SUP_MEDIA_AUDIO, callId_, reinterpret_cast<const uint8_t *>(pcm_), sizeof pcm_, 0);
    }

private:
    std::string callId_;
    MediaFn fn_;
    int16_t pcm_[kAudioFrameSamples];
};

class CallbackVideoSink : public wa::voip::VideoSink {
public:
    CallbackVideoSink(std::string callId, MediaFn fn) : callId_(std::move(callId)), fn_(std::move(fn)) {}
    void write(const wa::voip::VideoFrame &f) override
    {
        const unsigned arg = static_cast<unsigned>(f.rotation & 3) | (f.keyframe ? SUP_MEDIA_VIDEO_KEY : 0u);
        fn_(SUP_MEDIA_VIDEO, callId_, f.annexB.data(), f.annexB.size(), arg);
    }

private:
    std::string callId_;
    MediaFn fn_;
};

}  // namespace

void AudioRing::push(const uint8_t *pcm)
{
    std::vector<int16_t> frame(kAudioFrameSamples);
    std::memcpy(frame.data(), pcm, kAudioFrameSamples * sizeof(int16_t));
    std::lock_guard<std::mutex> lk(m_);
    if (frames_.size() >= capacity_) frames_.pop_front();
    frames_.push_back(std::move(frame));
}

bool AudioRing::pop(int16_t *pcm)
{
    std::lock_guard<std::mutex> lk(m_);
    if (frames_.empty()) return false;
    std::copy(frames_.front().begin(), frames_.front().end(), pcm);
    frames_.pop_front();
    return true;
}

std::shared_ptr<wa::voip::AudioSource> ringSource(std::shared_ptr<AudioRing> ring)
{
    return std::make_shared<RingSource>(std::move(ring));
}

std::shared_ptr<wa::voip::AudioSink> callbackSink(std::string callId, MediaFn fn)
{
    return std::make_shared<CallbackSink>(std::move(callId), std::move(fn));
}

std::shared_ptr<wa::voip::VideoSink> callbackVideoSink(std::string callId, MediaFn fn)
{
    return std::make_shared<CallbackVideoSink>(std::move(callId), std::move(fn));
}

}  // namespace sup::call
