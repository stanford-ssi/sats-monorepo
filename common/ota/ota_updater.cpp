#include "common/ota/ota_updater.hpp"

#include <cstring>

#include "common/ota/crc32.hpp"

namespace ota
{

namespace
{

uint8_t g_page[kFlashPageSize];
uint8_t g_header[kHeaderScanBytes];

} // namespace

const char *to_string(OtaResult result)
{
    switch (result) {
    case OtaResult::RebootingIntoUpdate: return "OTA OK: rebooting";
    case OtaResult::RebootingToA:
        return "OTA: on B, rebooting to A to continue";
    case OtaResult::BootInfoFailed: return "OTA ERR: boot info read failed";
    case OtaResult::NotPartitioned: return "OTA ERR: not booted from partition";
    case OtaResult::NoBPartition: return "OTA ERR: no B partition";
    case OtaResult::PartitionTableFailed:
        return "OTA ERR: partition table read failed";
    case OtaResult::EmptyImage: return "OTA ERR: image is empty";
    case OtaResult::ImageTooLarge: return "OTA ERR: image too large";
    case OtaResult::EraseFailed: return "OTA ERR: erase failed";
    case OtaResult::SourceReadFailed: return "OTA ERR: image read failed";
    case OtaResult::WriteFailed: return "OTA ERR: device write failed";
    case OtaResult::VerifyReadFailed: return "OTA ERR: verify read failed";
    case OtaResult::VerifyMismatch:
        return "OTA ERR: verify failed, staying on A";
    case OtaResult::NotTbyb: return "OTA ERR: image not TBYB, staying on A";
    case OtaResult::RebootFailed: return "OTA ERR: reboot failed";
    }
    return "OTA ERR: unknown";
}

std::optional<uint32_t> resume_token_from(const BootInfo &info)
{
    if (info.reboot_params[0] != kResumeMagic) {
        return std::nullopt;
    }
    return info.reboot_params[1];
}

OtaResult OtaUpdater::fail(OtaResult result)
{
    env_.report(to_string(result));
    return result;
}

// B may now hold part of an image, or one we refuse to boot. Wipe its first
// 4 KiB, where the bootrom looks for a header, so nothing there can boot.
// Best effort: we are failing anyway, and A is untouched.
OtaResult OtaUpdater::fail_and_invalidate(OtaResult result,
                                          PartitionLocation target)
{
    env_.feed_watchdog();
    if (device_.needs_erase()) {
        device_.erase_sector(target.offset);
    } else {
        std::memset(g_page, 0xFF, sizeof(g_page));
        for (uint32_t off = 0; off < kHeaderScanBytes; off += kFlashPageSize) {
            device_.write_page(target.offset + off, g_page);
        }
    }
    return fail(result);
}

// We are on B only if some A names us as its B. Any other partition must not
// reboot: it would come back to itself, resume, and reboot forever.
bool OtaUpdater::on_b_partition(int partition)
{
    for (int a = 0; a < kMaxPartitions; a++) {
        if (a != partition && bootrom_.b_partition_of(a) == partition) {
            return true;
        }
    }
    return false;
}

OtaResult OtaUpdater::run(ImageSource &image, uint32_t resume_token)
{
    env_.feed_watchdog();

    BootInfo info{};
    if (!bootrom_.boot_info(info)) {
        return fail(OtaResult::BootInfoFailed);
    }
    if (info.partition < 0) {
        return fail(OtaResult::NotPartitioned);
    }

    int b_index = bootrom_.b_partition_of(info.partition);
    if (b_index < 0) {
        if (!on_b_partition(info.partition)) {
            return fail(OtaResult::NoBPartition);
        }
        // B cannot update itself, since only A writes B. Hand over to A.
        if (!bootrom_.reboot_normal(kRebootDelayMs, kResumeMagic,
                                    resume_token)) {
            return fail(OtaResult::RebootFailed);
        }
        env_.report(to_string(OtaResult::RebootingToA));
        env_.flush();
        return OtaResult::RebootingToA;
    }

    // Everything below steps through B by sectors and pages, so a B that is
    // not whole aligned sectors could have us write outside it, even into A.
    PartitionLocation target{};
    if (!bootrom_.partition_location(b_index, target) ||
        target.offset % kFlashSectorSize != 0 ||
        target.size % kFlashSectorSize != 0) {
        return fail(OtaResult::PartitionTableFailed);
    }

    uint32_t size = image.size();
    if (size == 0) {
        return fail(OtaResult::EmptyImage);
    }
    if (size > target.size) {
        return fail(OtaResult::ImageTooLarge);
    }

    if (device_.needs_erase()) {
        for (uint32_t off = 0; off < size; off += kFlashSectorSize) {
            env_.feed_watchdog();
            if (!device_.erase_sector(target.offset + off)) {
                return fail_and_invalidate(OtaResult::EraseFailed, target);
            }
        }
    }

    // Neither device reliably reports a bad write (programming un-erased NOR
    // just yields garbage), so read everything back and compare CRCs.
    uint32_t crc = kCrc32Init;
    std::optional<OtaResult> err = write_image(image, target, crc);
    if (!err) {
        err = verify_image(target, size, crc);
    }
    if (!err && !target_is_tbyb(target, size)) {
        err = OtaResult::NotTbyb;
    }
    if (err) {
        return fail_and_invalidate(*err, target);
    }

    if (!bootrom_.reboot_into_update(kRebootDelayMs, target.offset)) {
        return fail(OtaResult::RebootFailed);
    }
    // Committed. If B fails its probation it needs a new image anyway.
    image.release();
    env_.report(to_string(OtaResult::RebootingIntoUpdate));
    env_.flush();
    return OtaResult::RebootingIntoUpdate;
}

std::optional<OtaResult> OtaUpdater::write_image(ImageSource &image,
                                                 PartitionLocation target,
                                                 uint32_t &crc)
{
    uint32_t size = image.size();
    for (uint32_t written = 0; written < size;) {
        env_.feed_watchdog();
        std::memset(g_page, 0xFF, sizeof(g_page));

        uint32_t want = size - written;
        if (want > kFlashPageSize) {
            want = kFlashPageSize;
        }

        // Fill the whole page before writing: advancing on a short read would
        // overlap the next write with this one, which corrupts NOR flash.
        for (uint32_t filled = 0; filled < want;) {
            size_t got = image.read(&g_page[filled], want - filled);
            if (got == 0 || got > want - filled) {
                return OtaResult::SourceReadFailed;
            }
            filled += static_cast<uint32_t>(got);
        }

        if (!device_.write_page(target.offset + written, g_page)) {
            return OtaResult::WriteFailed;
        }
        crc = crc32_update(crc, g_page, want);
        written += want;
    }
    return std::nullopt;
}

std::optional<OtaResult> OtaUpdater::verify_image(PartitionLocation target,
                                                  uint32_t size, uint32_t crc)
{
    uint32_t readback = kCrc32Init;
    for (uint32_t done = 0; done < size;) {
        env_.feed_watchdog();
        uint32_t chunk = size - done;
        if (chunk > kFlashPageSize) {
            chunk = kFlashPageSize;
        }
        if (!device_.read(target.offset + done, g_page, chunk)) {
            return OtaResult::VerifyReadFailed;
        }
        readback = crc32_update(readback, g_page, chunk);
        done += chunk;
    }
    if (readback != crc) {
        return OtaResult::VerifyMismatch;
    }
    return std::nullopt;
}

bool OtaUpdater::target_is_tbyb(PartitionLocation target, uint32_t size)
{
    env_.feed_watchdog();
    uint32_t to_scan = size < kHeaderScanBytes ? size : kHeaderScanBytes;
    for (uint32_t off = 0; off < to_scan; off += kFlashPageSize) {
        uint32_t chunk = to_scan - off;
        if (chunk > kFlashPageSize) {
            chunk = kFlashPageSize;
        }
        if (!device_.read(target.offset + off, &g_header[off], chunk)) {
            return false;
        }
    }
    return image_is_tbyb(g_header, to_scan);
}

} // namespace ota
