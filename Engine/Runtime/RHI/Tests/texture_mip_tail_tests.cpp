// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#include "null_render_device.h"
#include <gtest/gtest.h>
#include <vector>

namespace AE::Render::Tests {
TEST(TextureMipTailTest, ActualTextureAllocatesOnlyTailAndPreservesBytes) {
    NullRenderDevice device;
    const TextureDesc full{1024U, 1024U, TextureFormat::RGBA8Unorm, 11U, TextureColorSpace::Srgb};
    std::uint64_t bytes = 0;
    ASSERT_TRUE(CalculateTextureUploadByteCount(full, bytes));
    std::vector<std::byte> pixels(static_cast<std::size_t>(bytes));
    constexpr std::size_t omitted = 1024U * 1024U * 4U + 512U * 512U * 4U;
    pixels[omitted] = std::byte{0xfe};
    TextureDesc tail;
    std::span<const std::byte> data;
    ASSERT_TRUE(SelectTextureMipTailUpload(full, pixels, 2U, tail, data));
    EXPECT_EQ(tail.width, 256U);
    EXPECT_EQ(tail.height, 256U);
    EXPECT_EQ(tail.mipLevels, 9U);
    EXPECT_EQ(data.data(), pixels.data() + omitted);
    EXPECT_EQ(data.front(), std::byte{0xfe});
    EXPECT_LT(data.size(), pixels.size() / 15U);
    const auto texture = device.CreateTexture(tail, data);
    ASSERT_NE(texture, kInvalidTextureHandle);
    const auto descs = device.GetLiveTextureDescs();
    ASSERT_EQ(descs.size(), 1U);
    EXPECT_EQ(descs[0].width, 256U);
    EXPECT_EQ(descs[0].colorSpace, TextureColorSpace::Srgb);
    device.DestroyTexture(texture);
    EXPECT_TRUE(device.GetLiveTextureDescs().empty());
}
TEST(TextureMipTailTest, BlockCompressedNonPowerOfTwoTailHasExactBlockSize) {
    const TextureDesc full{19U, 11U, TextureFormat::BC7RGBA, 5U, TextureColorSpace::Srgb};
    std::uint64_t bytes = 0;
    ASSERT_TRUE(CalculateTextureUploadByteCount(full, bytes));
    std::vector<std::byte> pixels(static_cast<std::size_t>(bytes));
    TextureDesc tail;
    std::span<const std::byte> data;
    ASSERT_TRUE(SelectTextureMipTailUpload(full, pixels, 1U, tail, data));
    EXPECT_EQ(tail.width, 9U); EXPECT_EQ(tail.height, 5U);
    std::uint64_t expected = 0;
    ASSERT_TRUE(CalculateTextureUploadByteCount(tail, expected));
    EXPECT_EQ(data.size(), expected);
    NullRenderDevice device;
    ASSERT_NE(device.CreateTexture(tail, data), kInvalidTextureHandle);
    EXPECT_FALSE(SelectTextureMipTailUpload(full, std::span(pixels).first(pixels.size()-1U), 1U, tail, data));
    EXPECT_FALSE(SelectTextureMipTailUpload(full, pixels, 5U, tail, data));
    EXPECT_EQ(tail.width, 9U); // invalid requests cannot publish a partial descriptor
}
} // namespace AE::Render::Tests
