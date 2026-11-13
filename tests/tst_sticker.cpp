// SupCore/chat/sticker: a WebP sticker as a PNG the app can show.
#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include <stb_image.h>
#include <webp/encode.h>

#include "chat/sticker.h"

namespace {

// A 16x8 lossless WebP: left half opaque red, right half transparent.
sup::sticker::Bytes sample()
{
    std::vector<uint8_t> rgba(16 * 8 * 4, 0);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) {
            uint8_t *p = &rgba[(y * 16 + x) * 4];
            p[0] = 255;
            p[3] = 255;
        }
    uint8_t *out = nullptr;
    const size_t size = WebPEncodeLosslessRGBA(rgba.data(), 16, 8, 16 * 4, &out);
    sup::sticker::Bytes webp(out, out + size);
    WebPFree(out);
    return webp;
}

} // namespace

TEST(Sticker, WebpBecomesPngWithItsAlpha)
{
    sup::sticker::Bytes png;
    std::string error;
    ASSERT_TRUE(sup::sticker::toPng(sample(), &png, &error)) << error;
    ASSERT_GT(png.size(), 8u);
    EXPECT_EQ(std::memcmp(png.data(), "\x89PNG", 4), 0);
    int w = 0, h = 0, n = 0;
    unsigned char *px = stbi_load_from_memory(png.data(), int(png.size()), &w, &h, &n, 4);
    ASSERT_NE(px, nullptr);
    EXPECT_EQ(w, 16);
    EXPECT_EQ(h, 8);
    EXPECT_EQ(px[0], 255);           // red, opaque
    EXPECT_EQ(px[3], 255);
    EXPECT_EQ(px[(8 * 4) + 3], 0);   // the right half: clear
    stbi_image_free(px);
}

// The way back, for a sticker made from a photo: a PNG becomes a WebP that reads as the same picture.
TEST(Sticker, PngBecomesWebp)
{
    sup::sticker::Bytes png, webp, again;
    std::string error;
    ASSERT_TRUE(sup::sticker::toPng(sample(), &png, &error)) << error;
    ASSERT_TRUE(sup::sticker::toWebp(png, &webp, &error)) << error;
    ASSERT_GT(webp.size(), 12u);
    EXPECT_EQ(std::memcmp(webp.data(), "RIFF", 4), 0);
    ASSERT_TRUE(sup::sticker::toPng(webp, &again, &error)) << error;
    int w = 0, h = 0, n = 0;
    unsigned char *px = stbi_load_from_memory(again.data(), int(again.size()), &w, &h, &n, 4);
    ASSERT_NE(px, nullptr);
    EXPECT_EQ(w, 16);
    EXPECT_EQ(h, 8);
    EXPECT_GT(px[0], 200);           // red still (lossy)
    EXPECT_EQ(px[3], 255);
    EXPECT_EQ(px[(15 * 4) + 3], 0);  // the right edge: clear
    stbi_image_free(px);
    EXPECT_FALSE(sup::sticker::toWebp(sup::sticker::Bytes{'x'}, &webp, &error));
}

TEST(Sticker, RejectsWhatIsNotWebp)
{
    sup::sticker::Bytes png;
    std::string error;
    EXPECT_FALSE(sup::sticker::toPng(sup::sticker::Bytes{'R', 'I', 'F', 'F'}, &png, &error));
    EXPECT_FALSE(error.empty());
}
