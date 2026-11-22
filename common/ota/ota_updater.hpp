// ota_updater.hpp
//
// The over-the-air update procedure, kept free of any hardware so it can be
// exercised on the host. Everything it touches comes in through the small
// interfaces below; a board supplies real ones (the bootrom, its boot flash
// or MRAM, wherever the staged image is stored) and the tests supply fakes.
//
// The model, inherited from SAMWISE:
//   - Partition A is a permanent golden image. Nothing ever writes it.
//   - Partition B is the only slot an update lands in.
//   - The new image must be Try-Before-You-Buy, and we never "buy" it, so if
//     it ever hangs the bootrom falls back to A on its own.
//   - An update asked for while running on B reboots to A first, carrying
//     the request across in the reboot parameters so A resumes it without
//     the ground having to resend (see resume_token_from).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "common/ota/picobin.hpp"

namespace ota
{

// What the bootrom tells us about how we came up.
struct BootInfo
{
    int partition;             // partition we are running from, < 0 if none
    uint32_t reboot_params[2]; // p0/p1 of the reboot that brought us here
};

// The bootrom calls OTA needs. On an RP2350 these are thin wrappers over
// rom_get_boot_info, rom_get_b_partition, rom_get_partition_table_info and
// rom_reboot.
class Bootrom
{
public:
    virtual ~Bootrom() = default;

    virtual bool boot_info(BootInfo &out) = 0;

    // The B partner of partition `a`, or a negative value if `a` has none,
    // which is how we tell that we are already running from B.
    virtual int b_partition_of(int a) = 0;

    // Where partition `index` lives on the boot device.
    virtual bool partition_location(int index, PartitionLocation &out) = 0;

    // A plain reboot, handing p0/p1 to the next boot.
    virtual bool reboot_normal(uint32_t delay_ms, uint32_t p0, uint32_t p1) = 0;

    // A FLASH_UPDATE reboot into the image at `device_offset`, which tells
    // the bootrom to try the newly written partition.
    virtual bool reboot_into_update(uint32_t delay_ms,
                                    uint32_t device_offset) = 0;
};

// The chip the RP2350 executes from: QSPI NOR flash on a dev board, MRAM on
// the flight board. They differ in one way that matters here: NOR flash must
// be erased before it is programmed, MRAM must not be and has no erase.
//
// Implementations own their own critical sections (e.g. disabling
// interrupts around a flash program), since only they know what is needed.
class BootDevice
{
public:
    virtual ~BootDevice() = default;

    virtual bool needs_erase() const = 0;
    virtual bool erase_sector(uint32_t offset) = 0;

    // Always called with exactly kFlashPageSize bytes at a page boundary.
    virtual bool write_page(uint32_t offset, const uint8_t *data) = 0;

    // Read back from an absolute device offset, at most kFlashPageSize bytes
    // at a time. This must not go through XIP: the RP2350 remaps the XIP
    // window to the running partition, so an address inside the target
    // partition is out of bounds from there.
    virtual bool read(uint32_t offset, uint8_t *data, size_t len) = 0;
};

// The staged image, wherever it was uploaded to. Its integrity is the
// source's problem (e.g. a CRC checked when the file is opened); OTA only
// checks that what lands in the partition matches what it read.
class ImageSource
{
public:
    virtual ~ImageSource() = default;

    virtual uint32_t size() const = 0;

    // Reads up to `len` of the next bytes. Returns how many were read; 0 is
    // an error, since OTA never asks past the end.
    virtual size_t read(uint8_t *data, size_t len) = 0;

    // The image is in the partition and verified; the staged copy can go.
    // Failing here is not fatal.
    virtual bool release() = 0;
};

// Everything else OTA needs from the running system.
class Environment
{
public:
    virtual ~Environment() = default;

    // Called between every page and sector, so a long update never trips
    // the watchdog.
    virtual void feed_watchdog() = 0;

    // A short human readable status line for the ground.
    virtual void report(const char *msg) = 0;

    // Push any queued reports out before a reboot, so the ground can tell a
    // finished update from a dead radio.
    virtual void flush() = 0;
};

enum class OtaResult
{
    RebootingIntoUpdate, // success: B written, verified, rebooting to it
    RebootingToA,        // running on B, handed the request over to A
    BootInfoFailed,
    NotPartitioned,
    NoBPartition, // the running partition is neither an A with a B nor a B
    PartitionTableFailed,
    EmptyImage,
    ImageTooLarge,
    EraseFailed,
    SourceReadFailed,
    WriteFailed,
    VerifyReadFailed,
    VerifyMismatch,
    NotTbyb,
    RebootFailed,
};

const char *to_string(OtaResult result);

// Marker in reboot param p0 meaning "p1 is an OTA request to resume".
constexpr uint32_t kResumeMagic = 0x07AC0DE5u;

// The bootrom reboots this long after it accepts a reboot request. The last
// report is sent and flushed inside that window, after the bootrom has
// accepted, so the ground never hears "rebooting" for a reboot that failed.
constexpr uint32_t kRebootDelayMs = 1000;
constexpr uint32_t kRebootToADelayMs = 200;

// The RP2350 partition table holds at most this many partitions.
constexpr int kMaxPartitions = 16;

// If this boot was a handover from B, the token B was given. Worst case for
// stale params from some unrelated reboot is an update that asks for an
// image that is not there, which fails harmlessly.
std::optional<uint32_t> resume_token_from(const BootInfo &info);

// Not reentrant: every instance shares one set of static buffers, so the
// 4.25 KiB they need never lands on the caller's stack.
class OtaUpdater
{
public:
    OtaUpdater(Bootrom &bootrom, BootDevice &device, Environment &env)
        : bootrom_(bootrom), device_(device), env_(env)
    {}

    // Writes `image` to partition B and reboots into it.
    //
    // `resume_token` is whatever the caller needs to find this image again
    // (e.g. a packed file name); if we are on B it is handed to A across
    // the reboot. Only returns on failure, or with a reboot pending.
    OtaResult run(ImageSource &image, uint32_t resume_token);

private:
    OtaResult fail(OtaResult result);
    OtaResult fail_and_invalidate(OtaResult result, PartitionLocation target);
    bool on_b_partition(int partition);
    void invalidate(PartitionLocation target);
    bool write_image(ImageSource &image, PartitionLocation target,
                     uint32_t &crc, OtaResult &err);
    bool verify_image(PartitionLocation target, uint32_t size, uint32_t crc,
                      OtaResult &err);
    bool target_is_tbyb(PartitionLocation target, uint32_t size);

    Bootrom &bootrom_;
    BootDevice &device_;
    Environment &env_;
};

} // namespace ota
