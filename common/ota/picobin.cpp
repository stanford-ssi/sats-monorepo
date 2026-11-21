#include "common/ota/picobin.hpp"

#include <cstring>

namespace ota
{

namespace
{

uint32_t load_word(const uint8_t *p)
{
    uint32_t word;
    std::memcpy(&word, p, sizeof(word)); // picobin is little endian, as are we
    return word;
}

} // namespace

std::optional<uint16_t> image_type_flags(const uint8_t *image, size_t len)
{
    if (image == nullptr) {
        return std::nullopt;
    }

    for (size_t i = 0; i + 4 <= len; i += 4) {
        if (load_word(&image[i]) != kPicobinBlockMarkerStart) {
            continue;
        }

        // Walk the items that follow the marker. Bounded, so a corrupt
        // block cannot keep us here.
        size_t p = i + 4;
        for (int item = 0; item < 16 && p + 4 <= len; item++) {
            uint32_t hdr = load_word(&image[p]);
            uint32_t type = hdr & 0xFFu;
            uint32_t size_words =
                (type & 0x80u) ? ((hdr >> 8) & 0xFFFFu) : ((hdr >> 8) & 0xFFu);

            if (type == kPicobinItemImageType) {
                return static_cast<uint16_t>((hdr >> 16) & 0xFFFFu);
            }
            if (size_words == 0) {
                break; // malformed
            }
            p += size_words * 4;
        }
    }
    return std::nullopt;
}

bool image_is_tbyb(const uint8_t *image, size_t len)
{
    std::optional<uint16_t> flags = image_type_flags(image, len);
    return flags.has_value() && (*flags & kImageTypeTbybBit) != 0;
}

} // namespace ota
