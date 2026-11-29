// ota_updater.hpp
//
// The over-the-air update procedure, free of hardware so it runs on the host.
// A board supplies the interfaces below; the tests supply fakes.
//
// The model, inherited from SAMWISE:
//   - Partition A is a permanent golden image. Nothing ever writes it.
//   - Partition B is the only slot an update lands in.
//   - The new image must be Try-Before-You-Buy, and we never call
//     rom_explicit_buy, so if it ever hangs the bootrom falls back to A. An
//     image without the flag is committed on first boot, and if it then
//     hangs nothing brings the satellite back, so we refuse to boot one.
//   - An update asked for while on B reboots to A first, carrying the
//     request across in the reboot parameters (see resume_token_from).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "common/ota/picobin.hpp"

namespace ota
{

struct BootInfo
{
    int partition;             // partition we are running from, < 0 if none
    uint32_t reboot_params[2]; // p0/p1 of the reboot that brought us here
};

// Thin wrappers over rom_get_boot_info, rom_get_b_partition,
// rom_get_partition_table_info and rom_reboot.
class Bootrom
{
public:
    virtual ~Bootrom() = default;

    virtual bool boot_info(BootInfo &out) = 0;

    // The B partner of partition `a`, or negative if it has none.
    virtual int b_partition_of(int a) = 0;

    virtual bool partition_location(int index, PartitionLocation &out) = 0;

    // A plain reboot, handing p0/p1 to the next boot.
    virtual bool reboot_normal(uint32_t delay_ms, uint32_t p0, uint32_t p1) = 0;

    // A FLASH_UPDATE reboot, which has the bootrom try the image at
    // `device_offset`.
    virtual bool reboot_into_update(uint32_t delay_ms,
                                    uint32_t device_offset) = 0;
};

// The chip the RP2350 executes from: NOR flash on a dev board, MRAM on the
// flight board. NOR must be erased before it is programmed; MRAM has no erase.
// Implementations own their critical sections (e.g. interrupts off around a
// flash program).
class BootDevice
{
public:
    virtual ~BootDevice() = default;

    virtual bool needs_erase() const = 0;
    virtual bool erase_sector(uint32_t offset) = 0;

    // Always exactly kFlashPageSize bytes at a page boundary.
    virtual bool write_page(uint32_t offset, const uint8_t *data) = 0;

    // At most kFlashPageSize bytes from an absolute device offset. Must not
    // go through XIP, which the RP2350 remaps to the running partition.
    virtual bool read(uint32_t offset, uint8_t *data, size_t len) = 0;
};

// The staged image. Its own integrity (e.g. a CRC checked on open) is the
// source's job; OTA checks that what lands in B matches what it read.
class ImageSource
{
public:
    virtual ~ImageSource() = default;

    virtual uint32_t size() const = 0;

    // Reads up to `len` of the next bytes and returns how many; 0 is an
    // error, since OTA never reads past the end.
    virtual size_t read(uint8_t *data, size_t len) = 0;

    // The image is in B and the reboot is committed; the staged copy can go.
    virtual void release() = 0;
};

class Environment
{
public:
    virtual ~Environment() = default;

    // Called between every page and sector.
    virtual void feed_watchdog() = 0;

    // A short status line for the ground.
    virtual void report(const char *msg) = 0;

    // Send any queued reports now; a reboot is coming.
    virtual void flush() = 0;
};

enum class OtaResult
{
    RebootingIntoUpdate, // success: B written, verified, rebooting to it
    RebootingToA,        // on B, handed the request over to A
    BootInfoFailed,
    NotPartitioned,
    NoBPartition, // running partition is neither an A with a B nor a B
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

// The bootrom reboots this long after accepting a reboot. The final report
// is sent in that window, so it never claims a reboot that was refused.
constexpr uint32_t kRebootDelayMs = 1000;

// The RP2350 partition table holds at most this many partitions.
constexpr int kMaxPartitions = 16;

// The token B handed over, if this boot was a handover from B. Stale params
// from an unrelated reboot just ask for an image that is not there.
std::optional<uint32_t> resume_token_from(const BootInfo &info);

// Not reentrant: all instances share static buffers, which keeps 4.25 KiB
// off the caller's stack.
class OtaUpdater
{
public:
    OtaUpdater(Bootrom &bootrom, BootDevice &device, Environment &env)
        : bootrom_(bootrom), device_(device), env_(env)
    {}

    // Writes `image` to B and reboots into it. `resume_token` is whatever
    // the caller needs to find the image again; on B it is handed to A.
    OtaResult run(ImageSource &image, uint32_t resume_token);

private:
    OtaResult fail(OtaResult result);
    OtaResult fail_and_invalidate(OtaResult result, PartitionLocation target);
    bool on_b_partition(int partition);
    std::optional<OtaResult>
    write_image(ImageSource &image, PartitionLocation target, uint32_t &crc);
    std::optional<OtaResult> verify_image(PartitionLocation target,
                                          uint32_t size, uint32_t crc);
    bool target_is_tbyb(PartitionLocation target, uint32_t size);

    Bootrom &bootrom_;
    BootDevice &device_;
    Environment &env_;
};

} // namespace ota
