#include "common/ota/ota_updater.hpp"

#include <cstring>

#include "common/ota/crc32.hpp"

namespace ota
{

namespace
{

// Static rather than members or locals: the main loop's stack is not ours to
// spend on 4.25 KiB, and neither is the stack of whoever holds an updater.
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

// B may now hold part of an image, or a whole one we refuse to boot. Wipe its
// first 4 KiB, which is where the bootrom looks for an image's first block,
// so nothing can ever boot what is left there. Best effort: we are already
// failing, and A is untouched either way.
OtaResult OtaUpdater::fail_and_invalidate(OtaResult result,
                                          PartitionLocation target)
{
    invalidate(target);
    return fail(result);
}

void OtaUpdater::invalidate(PartitionLocation target)
{
    env_.feed_watchdog();
    if (device_.needs_erase()) {
        device_.erase_sector(target.offset);
        return;
    }
    std::memset(g_page, 0xFF, sizeof(g_page));
    for (uint32_t off = 0; off < kHeaderScanBytes; off += kFlashPageSize) {
        device_.write_page(target.offset + off, g_page);
    }
}

// We are on B if some A names us as its B partner. Only that case reboots to
// A: a partition that is neither an A with a B nor a B gets an error, since a
// reboot from there would come straight back to the same partition, resume
// the request, and reboot again, forever.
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

    // 1. Which partition are we on?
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
        // On B, which cannot update itself: A is the golden image and is
        // never written. Reboot to A and carry the request across so A picks
        // it up without the ground having to resend.
        if (!bootrom_.reboot_normal(kRebootToADelayMs, kResumeMagic,
                                    resume_token)) {
            return fail(OtaResult::RebootFailed);
        }
        env_.report(to_string(OtaResult::RebootingToA));
        env_.flush();
        return OtaResult::RebootingToA;
    }

    // 2. Where does B live, and does the image fit? Everything below steps
    // through B a sector and a page at a time, so a B that is not made of
    // whole sectors could have us erase or write outside it, possibly into A.
    PartitionLocation target{};
    if (!bootrom_.partition_location(b_index, target)) {
        return fail(OtaResult::PartitionTableFailed);
    }
    if (target.offset % kFlashSectorSize != 0 ||
        target.size % kFlashSectorSize != 0 || target.size == 0) {
        return fail(OtaResult::PartitionTableFailed);
    }

    uint32_t size = image.size();
    if (size == 0) {
        return fail(OtaResult::EmptyImage);
    }
    if (size > target.size) {
        return fail(OtaResult::ImageTooLarge);
    }

    // 3. Erase, if the device needs it. A sector at a time with the watchdog
    // fed in between: one erase over a whole partition takes seconds.
    if (device_.needs_erase()) {
        uint32_t erase_size =
            ((size + kFlashSectorSize - 1) / kFlashSectorSize) *
            kFlashSectorSize;
        for (uint32_t off = 0; off < erase_size; off += kFlashSectorSize) {
            env_.feed_watchdog();
            if (!device_.erase_sector(target.offset + off)) {
                return fail_and_invalidate(OtaResult::EraseFailed, target);
            }
        }
    }

    // 4. Program.
    OtaResult err{};
    uint32_t crc = kCrc32Init;
    if (!write_image(image, target, crc, err)) {
        return fail_and_invalidate(err, target);
    }

    // 5. Verify. Neither device reports a bad write reliably (programming
    // un-erased NOR flash silently yields garbage), so read it back. Catching
    // it here keeps us on A and lets us say so on this same pass.
    if (!verify_image(target, size, crc, err)) {
        return fail_and_invalidate(err, target);
    }

    // 6. Refuse anything that is not TBYB. A is untouched at this point, so
    // refusing costs nothing but a resend.
    env_.feed_watchdog();
    if (!target_is_tbyb(target, size)) {
        return fail_and_invalidate(OtaResult::NotTbyb, target);
    }

    // 7. Try B. The bootrom only reboots kRebootDelayMs after accepting, so
    // if it refuses we are still here with the staged image intact.
    if (!bootrom_.reboot_into_update(kRebootDelayMs, target.offset)) {
        return fail(OtaResult::RebootFailed);
    }

    // 8. The reboot is committed. The staged copy has served its purpose: if
    // B later fails its probation the image has to be replaced anyway, so
    // keeping it would not save an upload. Not fatal: the image is in B.
    image.release();

    // 9. Tell the ground, and make sure it goes out before the reboot.
    env_.report(to_string(OtaResult::RebootingIntoUpdate));
    env_.flush();
    return OtaResult::RebootingIntoUpdate;
}

bool OtaUpdater::write_image(ImageSource &image, PartitionLocation target,
                             uint32_t &crc, OtaResult &err)
{
    uint32_t size = image.size();
    uint32_t written = 0;

    while (written < size) {
        env_.feed_watchdog();
        std::memset(g_page, 0xFF, sizeof(g_page));

        uint32_t want = size - written;
        if (want > kFlashPageSize) {
            want = kFlashPageSize;
        }

        // Fill a whole page before writing. The device only takes page sized
        // writes, so advancing by a short read would make the next write
        // overlap this one: harmless on MRAM, corruption on NOR flash.
        uint32_t filled = 0;
        while (filled < want) {
            size_t got = image.read(&g_page[filled], want - filled);
            if (got == 0 || got > want - filled) {
                err = OtaResult::SourceReadFailed;
                return false;
            }
            filled += static_cast<uint32_t>(got);
        }

        if (!device_.write_page(target.offset + written, g_page)) {
            err = OtaResult::WriteFailed;
            return false;
        }

        crc = crc32_update(crc, g_page, filled);
        written += filled;
    }
    return true;
}

bool OtaUpdater::verify_image(PartitionLocation target, uint32_t size,
                              uint32_t crc, OtaResult &err)
{
    uint32_t readback = kCrc32Init;
    uint32_t verified = 0;

    while (verified < size) {
        env_.feed_watchdog();
        uint32_t chunk = size - verified;
        if (chunk > kFlashPageSize) {
            chunk = kFlashPageSize;
        }
        if (!device_.read(target.offset + verified, g_page, chunk)) {
            err = OtaResult::VerifyReadFailed;
            return false;
        }
        readback = crc32_update(readback, g_page, chunk);
        verified += chunk;
    }

    if (readback != crc) {
        err = OtaResult::VerifyMismatch;
        return false;
    }
    return true;
}

bool OtaUpdater::target_is_tbyb(PartitionLocation target, uint32_t size)
{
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
