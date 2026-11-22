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

// Writes a complete block at `at`: start marker, `items`, a LAST item sized
// to match, the offset to the next block in the loop, and the end marker.
// Returns the offset just past it.
size_t put_block(std::vector<uint8_t> &buf, size_t at,
                 const std::vector<uint32_t> &items, int32_t next = 0)
{
    put_word(buf, at, kPicobinBlockMarkerStart);
    size_t p = at + 4;
    for (uint32_t item : items) {
        put_word(buf, p, item);
        p += 4;
    }
    put_word(buf, p, kPicobinItemLast | (uint32_t(items.size()) << 8));
    put_word(buf, p + 4, uint32_t(next));
    put_word(buf, p + 8, kPicobinBlockMarkerEnd);
    return p + 12;
}

TEST(PicobinTest, FindsImageTypeInAWellFormedBlock)
{
    std::vector<uint8_t> img(64, 0xAA);
    put_block(img, 0, {image_type_item(kTbybBuildFlags)});

    ASSERT_EQ(image_type_flags(img.data(), img.size()), kTbybBuildFlags);
    EXPECT_TRUE(image_is_tbyb(img.data(), img.size()));
}

TEST(PicobinTest, NormalBuildIsNotTbyb)
{
    std::vector<uint8_t> img(64, 0xAA);
    put_block(img, 0, {image_type_item(kNormalBuildFlags)});

    EXPECT_FALSE(image_is_tbyb(img.data(), img.size()));
}

TEST(PicobinTest, BlockNeedNotBeAtTheStart)
{
    // The SDK puts the block after the vector table, and the bootrom accepts
    // one anywhere in the first 4 KiB.
    std::vector<uint8_t> img(kHeaderScanBytes, 0x00);
    put_block(img, 0xE00, {image_type_item(kTbybBuildFlags)});

    EXPECT_TRUE(image_is_tbyb(img.data(), img.size()));
}

TEST(PicobinTest, SkipsOtherItemsIncludingTwoByteSizes)
{
    std::vector<uint8_t> img(64, 0x00);
    put_block(img, 0,
              {// A one byte size item (type 0x10) of 2 words.
               0x10u | (2u << 8), 0,
               // A two byte size item (type 0x81, bit 7 set) of 3 words.
               0x81u | (3u << 8), 0, 0, image_type_item(kTbybBuildFlags)});

    EXPECT_EQ(image_type_flags(img.data(), img.size()), kTbybBuildFlags);
}

TEST(PicobinTest, ImagesWithoutAHeaderAreRejected)
{
    std::vector<uint8_t> img(1024, 0xAA);
    EXPECT_FALSE(image_type_flags(img.data(), img.size()).has_value());
    EXPECT_FALSE(image_is_tbyb(img.data(), img.size()));
    EXPECT_FALSE(image_is_tbyb(nullptr, 0));
}

TEST(PicobinTest, StrayMarkerWithoutAnEndIsNotABlock)
{
    // Data that happens to hold the start marker followed by something that
    // looks like a TBYB IMAGE_TYPE item, but no LAST item or end marker.
    std::vector<uint8_t> img(256, 0x00);
    put_word(img, 0x40, kPicobinBlockMarkerStart);
    put_word(img, 0x44, image_type_item(kTbybBuildFlags));

    EXPECT_FALSE(image_is_tbyb(img.data(), img.size()));
}

TEST(PicobinTest, StrayMarkerBeforeTheRealBlockIsSkipped)
{
    std::vector<uint8_t> img(256, 0x00);
    put_word(img, 0x10, kPicobinBlockMarkerStart);
    put_word(img, 0x14, image_type_item(kTbybBuildFlags)); // never closed
    put_block(img, 0x80, {image_type_item(kNormalBuildFlags)});

    EXPECT_EQ(image_type_flags(img.data(), img.size()), kNormalBuildFlags);
    EXPECT_FALSE(image_is_tbyb(img.data(), img.size()));
}

TEST(PicobinTest, LastItemSizeMustMatch)
{
    std::vector<uint8_t> img(64, 0x00);
    size_t end = put_block(img, 0, {image_type_item(kTbybBuildFlags)});
    put_word(img, end - 12, kPicobinItemLast | (5u << 8)); // claims 5 words

    EXPECT_FALSE(image_is_tbyb(img.data(), img.size()));
}

TEST(PicobinTest, MissingEndMarkerIsRejected)
{
    std::vector<uint8_t> img(64, 0x00);
    size_t end = put_block(img, 0, {image_type_item(kTbybBuildFlags)});
    put_word(img, end - 4, 0);

    EXPECT_FALSE(image_is_tbyb(img.data(), img.size()));
}

TEST(PicobinTest, EveryImageTypeInTheLoopMustBeTbyb)
{
    // Two blocks linked into a loop; the bootrom could settle on either.
    std::vector<uint8_t> img(512, 0x00);
    put_block(img, 0x000, {image_type_item(kTbybBuildFlags)}, 0x100);
    put_block(img, 0x100, {image_type_item(kNormalBuildFlags)}, -0x100);
    EXPECT_FALSE(image_is_tbyb(img.data(), img.size()));

    put_block(img, 0x100, {image_type_item(kTbybBuildFlags)}, -0x100);
    EXPECT_TRUE(image_is_tbyb(img.data(), img.size()));
}

TEST(PicobinTest, LoopLeavingTheBufferIsRejected)
{
    std::vector<uint8_t> img(64, 0x00);
    put_block(img, 0, {image_type_item(kTbybBuildFlags)}, 0x1000);

    EXPECT_FALSE(image_is_tbyb(img.data(), img.size()));
}

TEST(PicobinTest, LoopThatNeverClosesIsRejected)
{
    // Block 2 points at itself, so the walk never gets back to block 1.
    std::vector<uint8_t> img(512, 0x00);
    put_block(img, 0x000, {image_type_item(kTbybBuildFlags)}, 0x100);
    put_block(img, 0x100, {image_type_item(kTbybBuildFlags)}, 0);

    EXPECT_FALSE(image_is_tbyb(img.data(), img.size()));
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
