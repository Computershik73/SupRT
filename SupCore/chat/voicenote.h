// Voice notes between the phone's audio and WhatsApp's. SupRT only: Sup's
// MeeGo played and recorded Opus through GStreamer; WinRT 8.1 does neither -
// MediaElement plays no Opus, MediaCapture records no Ogg. So the app records
// PCM WAV and plays WAV, and the core, which links libopus for baileys'
// waveforms anyway, converts both ways (sup_voice_encode / sup_voice_decode,
// Shared/sup_core.h): a voice note goes out as WhatsApp's own - Ogg/Opus,
// 16 kHz mono, 20 ms frames - and one that came in is played from a WAV made
// next to it.
//
// Plain functions, no state: the app calls them on its own worker thread,
// with or without a core open (supd runs the core in another process).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sup::voice {

using Bytes = std::vector<uint8_t>;

// A RIFF WAV (PCM 8/16/24/32-bit, float, extensible; any rate, any channels:
// the first channel, resampled to 16 kHz) -> Ogg/Opus. False with *error.
bool encode(const Bytes &wav, Bytes *ogg, std::string *error);

// Ogg/Opus (any channels: mixed down) -> a 16 kHz mono 16-bit WAV. False with *error.
bool decode(const Bytes &ogg, Bytes *wav, std::string *error);

} // namespace sup::voice
