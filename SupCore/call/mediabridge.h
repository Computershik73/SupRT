#pragma once

// A call's media between baileys and the app's C callback (voip spec §3.4,
// sup_core.h's media channel). baileys reads and writes 16 kHz mono float PCM
// in 60 ms frames on the call's media thread; the app speaks int16 frames and
// Annex B access units through sup_media_fn / sup_core_media_post.
//
// - Captured audio arrives on the app's audio thread, whenever it has a frame:
//   AudioRing holds a few (full: the oldest goes - lag is worse than a gap)
//   and the source baileys reads never waits - an empty ring is silence.
// - What baileys hands out goes straight to the callback on the media thread,
//   never through the dispatcher (the database's thread): the app copies it.
// - The scaling is baileys' own (voip/audio_io.cpp): int16 / 32768 in,
//   lround(x * 32767) clamped out.

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "voip/call.h"

namespace sup::call {

using MediaFn = std::function<void(unsigned kind, const std::string &callId, const uint8_t *data, size_t len,
                                   unsigned arg)>;

// The app's captured frames for one call; any thread.
class AudioRing {
public:
    explicit AudioRing(size_t frames = 3) : capacity_(frames) {}
    // 960 samples as the app's bytes (1920, any alignment); full: the oldest frame goes.
    void push(const uint8_t *pcm);
    bool pop(int16_t *pcm);         // false: empty

private:
    std::mutex m_;
    std::deque<std::vector<int16_t>> frames_;
    size_t capacity_;
};

// Empty ring -> silence; read() is always true (the call goes on).
std::shared_ptr<wa::voip::AudioSource> ringSource(std::shared_ptr<AudioRing> ring);
// Each frame -> fn(SUP_MEDIA_AUDIO, callId, int16 PCM bytes, 1920, 0).
std::shared_ptr<wa::voip::AudioSink> callbackSink(std::string callId, MediaFn fn);
// Each picture -> fn(SUP_MEDIA_VIDEO, callId, Annex B, rotation | SUP_MEDIA_VIDEO_KEY).
std::shared_ptr<wa::voip::VideoSink> callbackVideoSink(std::string callId, MediaFn fn);

}  // namespace sup::call
