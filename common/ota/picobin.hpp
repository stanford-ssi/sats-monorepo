// picobin.hpp
//
// Just enough of the RP2350 picobin / partition table formats for OTA to
// decide where an image goes and whether it is safe to boot. Constants come
// from the pico-sdk (src/common/boot_picobin_headers/include/boot/picobin.h);
// they are restated here so this stays buildable on the host.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

namespace ota
{

constexpr uint32_t kFlashPageSize = 256;
constexpr uint32_t kFlashSectorSize = 4096;

constexpr uint32_t kPicobinBlockMarkerStart = 0xffffded3u;
constexpr uint32_t kPicobinBlockMarkerEnd = 0xab123579u;
constexpr uint32_t kPicobinItemImageType = 0x42u;
constexpr uint32_t kPicobinItemLast = 0xffu;
constexpr uint16_t kImageTypeTbybBit = 0x8000u;

// The bootrom only looks for an image's first block in its first 4 KiB, so
// that is all we need to search too.
constexpr uint32_t kHeaderScanBytes = 4096;

// A block is: the start marker, a run of items, a LAST item whose size is the
// number of words of items before it, a word giving the offset from this
// block's start to the next block in the loop (0 for a loop of one), and the
// end marker. Item headers keep the type in the low byte; bit 7 of the type
// selects a two byte size field rather than one. Sizes are in words.
//
// Returns the IMAGE_TYPE flags of the last IMAGE_TYPE item in the block loop
// that starts at the first well formed block in `image`, or nothing if there
// is no such block, it carries no IMAGE_TYPE, or the loop leaves `image`.
std::optional<uint16_t> image_type_flags(const uint8_t *image, size_t len);

// True only if `image` carries the Try-Before-You-Buy flag: every IMAGE_TYPE
// item in its block loop must have it, so it cannot matter which one the
// bootrom settles on. An image that cannot be parsed is reported as not
// TBYB: it is not one to reboot into.
//
// This is the assumption the whole OTA safety model rests on. We never call
// rom_explicit_buy, so a TBYB image stays on probation and the bootrom falls
// back to partition A if it ever stops petting the watchdog. An image without
// the flag is committed the moment it boots, and if it then hangs nothing
// brings the satellite back.
bool image_is_tbyb(const uint8_t *image, size_t len);

struct PartitionLocation
{
    uint32_t offset; // bytes from the start of the boot device
    uint32_t size;   // bytes
};

// Decodes a partition's permissions_and_location word, as returned by
// rom_get_partition_table_info with PT_INFO_PARTITION_LOCATION_AND_FLAGS:
// first_sector is bits [12:0], last_sector bits [25:13], inclusive.
constexpr PartitionLocation decode_partition_location(uint32_t perms_and_loc)
{
    uint32_t first = perms_and_loc & 0x1FFFu;
    uint32_t last = (perms_and_loc >> 13) & 0x1FFFu;
    if (last < first) {
        return {first * kFlashSectorSize, 0};
    }
    return {first * kFlashSectorSize, (last - first + 1) * kFlashSectorSize};
}

// The partition index from a bootrom boot_word, laid out (MSB to LSB) as
// tbyb[31:24] | partition[23:16] | boot_type[15:8] | diagnostic[7:0].
// Negative means no partition (e.g. booted from RAM).
constexpr int boot_word_partition(uint32_t boot_word)
{
    return static_cast<int8_t>((boot_word >> 16) & 0xFFu);
}

} // namespace ota
