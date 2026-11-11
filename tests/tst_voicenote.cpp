// SupCore/chat/voicenote: a WAV out as WhatsApp's Ogg/Opus voice note, and one
// back as a WAV the app can play.
#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "chat/voicenote.h"
#include "utils/audio.h"

namespace {

using sup::voice::Bytes;

void put16(Bytes &b, uint16_t v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v >> 8)); }
void put32(Bytes &b, uint32_t v) { put16(b, uint16_t(v)); put16(b, uint16_t(v >> 16)); }

// A 16-bit PCM WAV of a 440 Hz tone, `seconds` long.
Bytes tone(uint32_t rate, uint16_t channels, double seconds)
{
    const uint32_t n = uint32_t(rate * seconds);
    Bytes b;
    b.insert(b.end(), {'R', 'I', 'F', 'F'});
    put32(b, 36 + n * channels * 2);
    b.insert(b.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    put32(b, 16);
    put16(b, 1);
    put16(b, channels);
    put32(b, rate);
    put32(b, rate * channels * 2);
    put16(b, uint16_t(channels * 2));
    put16(b, 16);
    b.insert(b.end(), {'d', 'a', 't', 'a'});
    put32(b, n * channels * 2);
    for (uint32_t i = 0; i < n; ++i)
        for (uint16_t c = 0; c < channels; ++c)
            put16(b, uint16_t(int16_t(12000 * std::sin(2 * M_PI * 440 * i / rate))));
    return b;
}

double rms(const Bytes &wav)
{
    double sum = 0;
    const size_t n = (wav.size() - 44) / 2;
    for (size_t i = 0; i < n; ++i) {
        const int16_t s = int16_t(wav[44 + 2 * i] | (wav[45 + 2 * i] << 8));
        sum += double(s) * s;
    }
    return n ? std::sqrt(sum / n) : 0;
}

} // namespace

TEST(VoiceNote, EncodesWhatsAppsOggOpus)
{
    Bytes ogg;
    std::string error;
    ASSERT_TRUE(sup::voice::encode(tone(16000, 1, 2.5), &ogg, &error)) << error;
    ASSERT_GT(ogg.size(), 100u);
    EXPECT_EQ(std::memcmp(ogg.data(), "OggS", 4), 0);
    EXPECT_EQ(std::memcmp(ogg.data() + 28, "OpusHead", 8), 0);
    // What baileys reads for the message's seconds and waveform.
    const std::optional<double> seconds = wa::utils::getAudioDuration(ogg);
    ASSERT_TRUE(seconds.has_value());
    EXPECT_NEAR(*seconds, 2.5, 0.01);
    const std::optional<wa::Bytes> waveform = wa::utils::getAudioWaveform(ogg);
    ASSERT_TRUE(waveform.has_value());
    EXPECT_EQ(waveform->size(), 64u);
}

TEST(VoiceNote, RoundTripKeepsLengthAndSound)
{
    Bytes ogg, wav;
    std::string error;
    ASSERT_TRUE(sup::voice::encode(tone(16000, 1, 1.0), &ogg, &error)) << error;
    ASSERT_TRUE(sup::voice::decode(ogg, &wav, &error)) << error;
    ASSERT_GE(wav.size(), 44u);
    EXPECT_EQ(std::memcmp(wav.data(), "RIFF", 4), 0);
    EXPECT_EQ((wav.size() - 44) / 2, 16000u);  // 1 s at 16 kHz, pre-skip and padding gone
    EXPECT_GT(rms(wav), 5000.0);               // the tone (12000 / sqrt 2), not silence
}

TEST(VoiceNote, OtherRatesAndStereoAreResampled)
{
    Bytes ogg, wav;
    std::string error;
    ASSERT_TRUE(sup::voice::encode(tone(44100, 2, 1.0), &ogg, &error)) << error;
    ASSERT_TRUE(sup::voice::decode(ogg, &wav, &error)) << error;
    EXPECT_NEAR(double((wav.size() - 44) / 2), 16000.0, 2.0);
}

TEST(VoiceNote, RejectsWhatIsNotAudio)
{
    Bytes out;
    std::string error;
    EXPECT_FALSE(sup::voice::encode(Bytes{'x', 'y'}, &out, &error));
    EXPECT_FALSE(error.empty());
    EXPECT_FALSE(sup::voice::decode(Bytes{'O', 'g', 'g', 'S'}, &out, &error));
    EXPECT_FALSE(sup::voice::decode(Bytes(), &out, &error));
}
