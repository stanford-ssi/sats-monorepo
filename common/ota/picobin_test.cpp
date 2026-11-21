#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <vector>

#include "common/ota/crc32.hpp"
#include "common/ota/picobin.hpp"

namespace
{

using namespace ota;

void put_word(std::vector<uint8_t> &buf, size_t at, uint32_t word)
{
    std::memcpy(&buf[at], &word, sizeof(word));
}

// An IMAGE_TYPE item: type in the low byte, a size of 1 word, flags on top.
uint32_t image_type_item(uint16_t flags)
{
    return kPicobinItemImageType | (1u << 8) | (uint32_t(flags) << 16);
}

// Flags read out of real builds: a TBYB build and a normal one differ only
// in bit 0x8000.
constexpr uint16_t kTbybBuildFlags = 0x9021;
constexpr uint16_t kNormalBuildFlags = 0x1021;

TEST(PicobinTest, FindsImageTypeRightAfterTheMarker)
{
    std::vector<uint8_t> img(64, 0xAA);
    put_word(img, 0, kPicobinBlockMarkerStart);
    put_word(img, 4, image_type_item(kTbybBuildFlags));

    ASSERT_EQ(image_type_flags(img.data(), img.size()), kTbybBuildFlags);
    EXPECT_TRUE(image_is_tbyb(img.data(), img.size()));
}

TEST(PicobinTest, NormalBuildIsNotTbyb)
{
    std::vector<uint8_t> img(64, 0xAA);
    put_word(img, 0, kPicobinBlockMarkerStart);
    put_word(img, 4, image_type_item(kNormalBuildFlags));

    EXPECT_FALSE(image_is_tbyb(img.data(), img.size()));
}

TEST(PicobinTest, MarkerNeedNotBeAtTheStart)
{
    // The SDK puts the block after the vector table, not at byte 0.
    std::vector<uint8_t> img(512, 0x00);
    put_word(img, 0x110, kPicobinBlockMarkerStart);
    put_word(img, 0x114, image_type_item(kTbybBuildFlags));

    EXPECT_TRUE(image_is_tbyb(img.data(), img.size()));
}

TEST(PicobinTest, SkipsOtherItemsIncludingTwoByteSizes)
{
    std::vector<uint8_t> img(64, 0x00);
    put_word(img, 0, kPicobinBlockMarkerStart);
    // A one byte size item (type 0x10) of 2 words.
    put_word(img, 4, 0x10u | (2u << 8));
    // A two byte size item (type 0x81, bit 7 set) of 3 words.
    put_word(img, 12, 0x81u | (3u << 8));
    put_word(img, 24, image_type_item(kTbybBuildFlags));

    EXPECT_EQ(image_type_flags(img.data(), img.size()), kTbybBuildFlags);
}

TEST(PicobinTest, ImagesWithoutAHeaderAreRejected)
{
    std::vector<uint8_t> img(1024, 0xAA);
    EXPECT_FALSE(image_type_flags(img.data(), img.size()).has_value());
    EXPECT_FALSE(image_is_tbyb(img.data(), img.size()));
    EXPECT_FALSE(image_is_tbyb(nullptr, 0));
}

TEST(PicobinTest, ZeroSizedItemDoesNotLoopForever)
{
    std::vector<uint8_t> img(64, 0x00);
    put_word(img, 0, kPicobinBlockMarkerStart);
    put_word(img, 4, 0x10u); // size 0: malformed

    EXPECT_FALSE(image_is_tbyb(img.data(), img.size()));
}

TEST(PicobinTest, ItemPastTheEndIsIgnored)
{
    // The marker is in range but the item it points at is cut off.
    std::vector<uint8_t> img(8, 0x00);
    put_word(img, 4, kPicobinBlockMarkerStart);

    EXPECT_FALSE(image_is_tbyb(img.data(), img.size()));
}

TEST(PicobinTest, DecodesPartitionLocation)
{
    // Program_B in SAMWISE's pt.json: sectors 40..77, 152 KiB.
    uint32_t loc = 40u | (77u << 13) | (0xABu << 26); // permission bits above
    PartitionLocation p = decode_partition_location(loc);
    EXPECT_EQ(p.offset, 0x28000u);
    EXPECT_EQ(p.size, 152u * 1024u);
}

TEST(PicobinTest, InvertedPartitionHasNoSize)
{
    PartitionLocation p = decode_partition_location(5u | (4u << 13));
    EXPECT_EQ(p.size, 0u);
}

TEST(PicobinTest, BootWordPartition)
{
    EXPECT_EQ(boot_word_partition(0x00010200u), 1);
    EXPECT_EQ(boot_word_partition(0x00FF0000u), -1);
}

TEST(Crc32Test, MatchesZlib)
{
    const char *check = "123456789";
    uint32_t crc =
        crc32_update(kCrc32Init, reinterpret_cast<const uint8_t *>(check), 9);
    EXPECT_EQ(crc32_final(crc), 0xCBF43926u);

    // zlib.crc32(b"\xaa" * 256)
    std::vector<uint8_t> page(256, 0xAA);
    EXPECT_EQ(crc32_final(crc32_update(kCrc32Init, page.data(), page.size())),
              0xafbd4cf6u);
}

TEST(Crc32Test, CanBeFedInPieces)
{
    std::vector<uint8_t> data(1000);
    for (size_t i = 0; i < data.size(); i++) {
        data[i] = uint8_t(i * 7);
    }
    uint32_t whole = crc32_update(kCrc32Init, data.data(), data.size());
    uint32_t parts = crc32_update(kCrc32Init, data.data(), 333);
    parts = crc32_update(parts, data.data() + 333, data.size() - 333);
    EXPECT_EQ(whole, parts);
}

} // namespace
