#include "common/ota/ota_updater.hpp"

#include <cstring>

#include "common/ota/crc32.hpp"

namespace ota
{

const char *to_string(OtaResult result)
{
    switch (result) {
    case OtaResult::RebootingIntoUpdate: return "OTA OK: rebooting";
    case OtaResult::RebootingToA:
        return "OTA: on B, rebooting to A to continue";
    case OtaResult::BootInfoFailed: return "OTA ERR: boot info read failed";
    case OtaResult::NotPartitioned: return "OTA ERR: not booted from partition";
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
        // On B, which cannot update itself: A is the golden image and is
        // never written. Reboot to A and carry the request across so A picks
        // it up without the ground having to resend.
        env_.report(to_string(OtaResult::RebootingToA));
        env_.flush();
        if (!bootrom_.reboot_normal(kRebootToADelayMs, kResumeMagic,
                                    resume_token)) {
            return fail(OtaResult::RebootFailed);
        }
        return OtaResult::RebootingToA;
    }

    // 2. Where does B live, and does the image fit?
    PartitionLocation target{};
    if (!bootrom_.partition_location(b_index, target)) {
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
                return fail(OtaResult::EraseFailed);
            }
        }
    }

    // 4. Program.
    OtaResult err{};
    uint32_t crc = kCrc32Init;
    if (!write_image(image, target, crc, err)) {
        return fail(err);
    }

    // 5. Verify. Neither device reports a bad write reliably (programming
    // un-erased NOR flash silently yields garbage), so read it back. Catching
    // it here keeps us on A and lets us say so on this same pass.
    if (!verify_image(target, size, crc, err)) {
        return fail(err);
    }

    // 6. Refuse anything that is not TBYB. A is untouched at this point, so
    // refusing costs nothing but a resend.
    env_.feed_watchdog();
    if (!target_is_tbyb(target, size)) {
        return fail(OtaResult::NotTbyb);
    }

    // 7. The staged copy has served its purpose. If B later fails its
    // probation the image has to be replaced anyway, so keeping it would not
    // save an upload. Not fatal: the image is already in B.
    image.release();

    // 8. Tell the ground, make sure it actually went out, and try B.
    env_.report(to_string(OtaResult::RebootingIntoUpdate));
    env_.flush();
    if (!bootrom_.reboot_into_update(kRebootDelayMs, target.offset)) {
        return fail(OtaResult::RebootFailed);
    }
    return OtaResult::RebootingIntoUpdate;
}

bool OtaUpdater::write_image(ImageSource &image, PartitionLocation target,
                             uint32_t &crc, OtaResult &err)
{
    uint32_t size = image.size();
    uint32_t written = 0;

    while (written < size) {
        env_.feed_watchdog();
        std::memset(page_, 0xFF, sizeof(page_));

        uint32_t want = size - written;
        if (want > kFlashPageSize) {
            want = kFlashPageSize;
        }

        // Fill a whole page before writing. The device only takes page sized
        // writes, so advancing by a short read would make the next write
        // overlap this one: harmless on MRAM, corruption on NOR flash.
        uint32_t filled = 0;
        while (filled < want) {
            size_t got = image.read(&page_[filled], want - filled);
            if (got == 0 || got > want - filled) {
                err = OtaResult::SourceReadFailed;
                return false;
            }
            filled += static_cast<uint32_t>(got);
        }

        if (!device_.write_page(target.offset + written, page_)) {
            err = OtaResult::WriteFailed;
            return false;
        }

        crc = crc32_update(crc, page_, filled);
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
        if (!device_.read(target.offset + verified, page_, chunk)) {
            err = OtaResult::VerifyReadFailed;
            return false;
        }
        readback = crc32_update(readback, page_, chunk);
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
    if (!device_.read(target.offset, header_, to_scan)) {
        return false;
    }
    return image_is_tbyb(header_, to_scan);
}

} // namespace ota
