#include "common/ota/picobin.hpp"

#include <cstring>

namespace ota
{

namespace
{

// A block loop is at most a handful of blocks; anything longer is corrupt.
constexpr int kMaxBlocksInLoop = 8;
constexpr int kMaxItemsInBlock = 32;

uint32_t load_word(const uint8_t *p)
{
    uint32_t word;
    std::memcpy(&word, p, sizeof(word)); // picobin is little endian, as are we
    return word;
}

struct BlockSummary
{
    bool has_image_type;
    uint16_t image_type_flags;
    int32_t next_block_offset; // relative to this block's start marker
};

// Parses the block whose start marker is at `at`. Only a block that runs all
// the way to a consistent LAST item and the end marker counts: a stray word
// that happens to equal the start marker is not a block.
std::optional<BlockSummary> parse_block(const uint8_t *image, size_t len,
                                        size_t at)
{
    if (at + 4 > len || load_word(&image[at]) != kPicobinBlockMarkerStart) {
        return std::nullopt;
    }

    BlockSummary block{false, 0, 0};
    size_t p = at + 4;
    uint32_t item_words = 0;

    for (int item = 0; item < kMaxItemsInBlock; item++) {
        if (p + 4 > len) {
            return std::nullopt;
        }
        uint32_t hdr = load_word(&image[p]);
        uint32_t type = hdr & 0xFFu;
        uint32_t size_words =
            (type & 0x80u) ? ((hdr >> 8) & 0xFFFFu) : ((hdr >> 8) & 0xFFu);

        if (type == kPicobinItemLast) {
            // LAST's size is the words of all the items before it, then the
            // next-block offset, then the end marker.
            if (size_words != item_words || p + 12 > len ||
                load_word(&image[p + 8]) != kPicobinBlockMarkerEnd) {
                return std::nullopt;
            }
            block.next_block_offset =
                static_cast<int32_t>(load_word(&image[p + 4]));
            return block;
        }

        if (size_words == 0) {
            return std::nullopt;
        }
        if (type == kPicobinItemImageType) {
            block.has_image_type = true;
            block.image_type_flags =
                static_cast<uint16_t>((hdr >> 16) & 0xFFFFu);
        }
        item_words += size_words;
        p += size_t(size_words) * 4;
    }
    return std::nullopt;
}

// Walks the block loop starting at the first well formed block. Calls
// `visit` for each block; returns false if the loop is malformed or leaves
// the buffer.
template <typename Visit>
bool walk_loop(const uint8_t *image, size_t len, Visit visit)
{
    if (image == nullptr) {
        return false;
    }

    for (size_t first = 0; first + 4 <= len; first += 4) {
        std::optional<BlockSummary> block = parse_block(image, len, first);
        if (!block) {
            continue;
        }

        size_t at = first;
        for (int n = 0; n < kMaxBlocksInLoop; n++) {
            visit(*block);

            int64_t next = int64_t(at) + block->next_block_offset;
            if (next == int64_t(first)) {
                return true; // back where we started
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
        return false; // never closed
    }
    return false;
}

} // namespace

std::optional<uint16_t> image_type_flags(const uint8_t *image, size_t len)
{
    std::optional<uint16_t> flags;
    bool ok = walk_loop(image, len, [&](const BlockSummary &b) {
        if (b.has_image_type) {
            flags = b.image_type_flags;
        }
    });
    return ok ? flags : std::nullopt;
}

bool image_is_tbyb(const uint8_t *image, size_t len)
{
    bool any = false;
    bool all_tbyb = true;
    bool ok = walk_loop(image, len, [&](const BlockSummary &b) {
        if (b.has_image_type) {
            any = true;
            all_tbyb &= (b.image_type_flags & kImageTypeTbybBit) != 0;
        }
    });
    return ok && any && all_tbyb;
}

} // namespace ota
