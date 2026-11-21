// crc32.hpp
//
// The zlib / IEEE 802.3 CRC-32, bitwise so it costs no table in flash. OTA
// uses it to check that what landed in the target partition is what was
// written; it runs once per page, so speed does not matter.
#pragma once

#include <cstddef>
#include <cstdint>

namespace ota
{

constexpr uint32_t kCrc32Init = 0xFFFFFFFFu;

// Feeds `len` bytes into a running CRC. Start from kCrc32Init and pass the
// result through crc32_final, which matches zlib.crc32(data).
constexpr uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return crc;
}

constexpr uint32_t crc32_final(uint32_t crc)
{
    return ~crc;
}

} // namespace ota
