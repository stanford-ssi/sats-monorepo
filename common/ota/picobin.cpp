#include "common/ota/picobin.hpp"

#include <cstring>
#include <optional>

namespace ota
{

namespace
{

// Limits so a corrupt header cannot keep us walking.
constexpr int kMaxBlocksInLoop = 8;
constexpr int kMaxItemsInBlock = 32;

uint32_t load_word(const uint8_t *p)
{
    uint32_t word;
    std::memcpy(&word, p, sizeof(word)); // picobin is little endian, as are we
    return word;
}

struct Block
{
    bool has_image_type;
    bool tbyb;
    int32_t next; // offset from this block's start to the next block
};

// Parses the block whose start marker is at `at`. Only one that runs all the
// way to a consistent LAST item and end marker counts, so a stray word equal
// to the start marker is not mistaken for a block.
std::optional<Block> parse_block(const uint8_t *image, size_t len, size_t at)
{
    if (at + 4 > len || load_word(&image[at]) != kPicobinBlockMarkerStart) {
        return std::nullopt;
    }

    Block block{false, true, 0};
    size_t p = at + 4;
    uint32_t item_words = 0;

    for (int item = 0; item < kMaxItemsInBlock && p + 4 <= len; item++) {
        uint32_t hdr = load_word(&image[p]);
        uint32_t type = hdr & 0xFFu;
        uint32_t size_words =
            (type & 0x80u) ? ((hdr >> 8) & 0xFFFFu) : ((hdr >> 8) & 0xFFu);

        if (type == kPicobinItemLast) {
            if (size_words != item_words || p + 12 > len ||
                load_word(&image[p + 8]) != kPicobinBlockMarkerEnd) {
                return std::nullopt;
            }
            block.next = static_cast<int32_t>(load_word(&image[p + 4]));
            return block;
        }
        if (size_words == 0) {
            return std::nullopt;
        }
        if (type == kPicobinItemImageType) {
            block.has_image_type = true;
            block.tbyb &= ((hdr >> 16) & kImageTypeTbybBit) != 0;
        }
        item_words += size_words;
        p += size_t(size_words) * 4;
    }
    return std::nullopt;
}

} // namespace

bool image_is_tbyb(const uint8_t *image, size_t len)
{
    if (image == nullptr) {
        return false;
    }

    // The first well formed block on a word boundary starts the loop.
    size_t first = 0;
    std::optional<Block> block;
    while (first + 4 <= len && !(block = parse_block(image, len, first))) {
        first += 4;
    }
    if (!block) {
        return false;
    }

    bool any_image_type = false;
    size_t at = first;
    for (int n = 0; n < kMaxBlocksInLoop; n++) {
        if (block->has_image_type) {
            if (!block->tbyb) {
                return false;
            }
            any_image_type = true;
        }

        int64_t next = int64_t(at) + block->next;
        if (next == int64_t(first)) {
            return any_image_type; // the loop closed
        }
        if (next < 0 || next >= int64_t(len) || (next & 3) != 0) {
            return false;
        }
        at = size_t(next);
        block = parse_block(image, len, at);
        if (!block) {
            return false;
        }
    }
    return false; // the loop never closed
}

} // namespace ota
