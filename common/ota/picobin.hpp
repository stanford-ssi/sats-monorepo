// picobin.hpp
//
// Just enough of the RP2350 picobin format for OTA to tell whether an image
// is safe to boot. Constants are from the pico-sdk's boot/picobin.h, restated
// so this builds on the host.
#pragma once

#include <cstddef>
#include <cstdint>

namespace ota
{

constexpr uint32_t kFlashPageSize = 256;
constexpr uint32_t kFlashSectorSize = 4096;

constexpr uint32_t kPicobinBlockMarkerStart = 0xffffded3u;
constexpr uint32_t kPicobinBlockMarkerEnd = 0xab123579u;
constexpr uint32_t kPicobinItemImageType = 0x42u;
constexpr uint32_t kPicobinItemLast = 0xffu;
constexpr uint16_t kImageTypeTbybBit = 0x8000u;

// The bootrom only looks for an image's first block in its first 4 KiB.
constexpr uint32_t kHeaderScanBytes = 4096;

struct PartitionLocation
{
    uint32_t offset; // bytes from the start of the boot device
    uint32_t size;   // bytes
};

// True only if `image` has a well formed block loop in which every
// IMAGE_TYPE item has the TBYB bit, so it does not matter which one the
// bootrom picks. Anything unparseable is not TBYB.
//
// A block is: start marker, items, a LAST item sized to the words of items
// before it, the offset to the next block in the loop (0 for a loop of one),
// end marker. An item's type is its low byte; bit 7 of the type selects a two
// byte size field rather than one. Sizes are in words.
bool image_is_tbyb(const uint8_t *image, size_t len);

} // namespace ota
