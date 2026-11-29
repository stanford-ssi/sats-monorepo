#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "common/ota/ota_updater.hpp"

namespace
{

using namespace ota;

// SAMWISE's layout (pt.json): A is sectors 2..39, B is sectors 40..77.
constexpr PartitionLocation kPartA{2 * kFlashSectorSize, 38 * kFlashSectorSize};
constexpr PartitionLocation kPartB{40 * kFlashSectorSize,
                                   38 * kFlashSectorSize};
constexpr uint32_t kDeviceSize = 128 * kFlashSectorSize;

class FakeBootrom : public Bootrom
{
public:
    bool boot_info(BootInfo &out) override
    {
        out = info;
        return boot_info_ok;
    }

    int b_partition_of(int a) override
    {
        return linked && a == 0 ? 1 : -1; // A (0) is paired with B (1)
    }

    bool partition_location(int index, PartitionLocation &out) override
    {
        auto it = partitions.find(index);
        if (!table_ok || it == partitions.end()) {
            return false;
        }
        out = it->second;
        return true;
    }

    bool reboot_normal(uint32_t delay_ms, uint32_t p0, uint32_t p1) override
    {
        normal_reboots++;
        last_delay_ms = delay_ms;
        last_p0 = p0;
        last_p1 = p1;
        return reboot_ok;
    }

    bool reboot_into_update(uint32_t delay_ms, uint32_t device_offset) override
    {
        update_reboots++;
        last_delay_ms = delay_ms;
        last_update_offset = device_offset;
        return reboot_ok;
    }

    BootInfo info{0, {0, 0}};
    bool boot_info_ok = true;
    bool table_ok = true;
    bool reboot_ok = true;
    bool linked = true;
    std::map<int, PartitionLocation> partitions{{0, kPartA}, {1, kPartB}};

    int normal_reboots = 0;
    int update_reboots = 0;
    uint32_t last_p0 = 0;
    uint32_t last_p1 = 0;
    uint32_t last_update_offset = 0;
    uint32_t last_delay_ms = 0;
};

// Models both boot devices. As MRAM a write simply stores. As NOR flash a
// program can only clear bits, so writing over un-erased flash leaves
// garbage rather than failing, exactly as the real part does.
class FakeDevice : public BootDevice
{
public:
    explicit FakeDevice(bool nor) : nor_(nor), mem(kDeviceSize, 0x00) {}

    bool needs_erase() const override
    {
        return nor_;
    }

    bool erase_sector(uint32_t offset) override
    {
        EXPECT_EQ(offset % kFlashSectorSize, 0u);
        erased_sectors.push_back(offset);
        std::memset(&mem[offset], 0xFF, kFlashSectorSize);
        return true;
    }

    bool write_page(uint32_t offset, const uint8_t *data) override
    {
        EXPECT_EQ(offset % kFlashPageSize, 0u);
        if (fail_writes) {
            return false;
        }
        for (uint32_t i = 0; i < kFlashPageSize; i++) {
            mem[offset + i] = nor_ ? (mem[offset + i] & data[i]) : data[i];
        }
        if (corrupt_writes) {
            mem[offset] ^= 0x01;
        }
        return true;
    }

    bool read(uint32_t offset, uint8_t *data, size_t len) override
    {
        EXPECT_LE(len, kFlashPageSize);
        if (fail_reads) {
            return false;
        }
        std::memcpy(data, &mem[offset], len);
        return true;
    }

    bool fail_writes = false;
    bool fail_reads = false;
    bool corrupt_writes = false;
    std::vector<uint32_t> erased_sectors;

private:
    bool nor_;

public:
    std::vector<uint8_t> mem;
};

class FakeImage : public ImageSource
{
public:
    explicit FakeImage(std::vector<uint8_t> bytes) : bytes_(std::move(bytes)) {}

    uint32_t size() const override
    {
        return static_cast<uint32_t>(bytes_.size());
    }

    size_t read(uint8_t *data, size_t len) override
    {
        if (fail_reads || pos_ >= fail_at) {
            return 0;
        }
        size_t n = len;
        if (n > max_chunk) {
            n = max_chunk;
        }
        if (n > bytes_.size() - pos_) {
            n = bytes_.size() - pos_;
        }
        std::memcpy(data, &bytes_[pos_], n);
        pos_ += n;
        return n;
    }

    void release() override
    {
        released = true;
    }

    size_t max_chunk = SIZE_MAX; // to model a filesystem returning short reads
    bool fail_reads = false;
    size_t fail_at = SIZE_MAX; // reads fail once this many bytes are out
    bool released = false;

private:
    std::vector<uint8_t> bytes_;
    size_t pos_ = 0;
};

class FakeEnv : public Environment
{
public:
    void feed_watchdog() override
    {
        feeds++;
    }

    void report(const char *msg) override
    {
        reports.emplace_back(msg);
    }

    void flush() override
    {
        flushes_after.push_back(reports.size());
    }

    int feeds = 0;
    std::vector<std::string> reports;
    std::vector<size_t> flushes_after; // reports queued at each flush
};

// A structurally valid image: patterned filler with a complete picobin block
// (start marker, IMAGE_TYPE, LAST, loop link, end marker) at `header_at`, laid
// out the way the SDK's crt0 emits it.
std::vector<uint8_t> make_image(size_t len, bool tbyb, size_t header_at = 0)
{
    std::vector<uint8_t> img(len);
    for (size_t i = 0; i < len; i++) {
        img[i] = uint8_t(i * 31 + 7);
    }
    if (len < header_at + 20) {
        return img; // too short to carry a header
    }
    const uint32_t words[] = {
        kPicobinBlockMarkerStart,
        kPicobinItemImageType | (1u << 8) |
            (uint32_t(tbyb ? 0x9021 : 0x1021) << 16),
        kPicobinItemLast | (1u << 8), // one word of items before it
        0,                            // a loop of one block
        kPicobinBlockMarkerEnd,
    };
    std::memcpy(&img[header_at], words, sizeof(words));
    return img;
}

// True if B's first 4 KiB, where the bootrom looks, hold no block at all.
bool b_is_unbootable(const FakeDevice &device)
{
    for (uint32_t off = 0; off < kHeaderScanBytes; off += 4) {
        uint32_t word;
        std::memcpy(&word, &device.mem[kPartB.offset + off], 4);
        if (word == kPicobinBlockMarkerStart) {
            return false;
        }
    }
    return true;
}

struct Rig
{
    explicit Rig(bool nor = false) : device(nor) {}

    OtaResult run(FakeImage &image, uint32_t token = 0)
    {
        OtaUpdater updater{bootrom, device, env};
        return updater.run(image, token);
    }

    bool b_holds(const std::vector<uint8_t> &img) const
    {
        return std::memcmp(&device.mem[kPartB.offset], img.data(),
                           img.size()) == 0;
    }

    FakeBootrom bootrom;
    FakeDevice device;
    FakeEnv env;
};

TEST(OtaUpdaterTest, WritesBAndRebootsIntoIt)
{
    Rig rig;
    std::vector<uint8_t> img = make_image(10000, true);
    FakeImage image{img};

    EXPECT_EQ(rig.run(image), OtaResult::RebootingIntoUpdate);
    EXPECT_TRUE(rig.b_holds(img));
    EXPECT_EQ(rig.bootrom.update_reboots, 1);
    EXPECT_EQ(rig.bootrom.last_update_offset, kPartB.offset);
    EXPECT_TRUE(image.released);
    EXPECT_TRUE(rig.device.erased_sectors.empty()); // MRAM: never erased
}

TEST(OtaUpdaterTest, FindsAHeaderPastTheFirstKibibyte)
{
    // The bootrom accepts a first block anywhere in the first 4 KiB.
    Rig rig;
    FakeImage image{make_image(8000, true, /*header_at=*/0xF00)};

    EXPECT_EQ(rig.run(image), OtaResult::RebootingIntoUpdate);
}

TEST(OtaUpdaterTest, NeverTouchesPartitionA)
{
    Rig rig;
    std::vector<uint8_t> before = rig.device.mem;
    FakeImage image{make_image(kPartB.size, true)}; // fills B exactly

    EXPECT_EQ(rig.run(image), OtaResult::RebootingIntoUpdate);
    EXPECT_TRUE(std::equal(before.begin(), before.begin() + kPartB.offset,
                           rig.device.mem.begin()));
    EXPECT_TRUE(
        std::equal(before.begin() + kPartB.offset + kPartB.size, before.end(),
                   rig.device.mem.begin() + kPartB.offset + kPartB.size));
}

TEST(OtaUpdaterTest, SuccessIsReportedAndFlushedBeforeTheReboot)
{
    Rig rig;
    FakeImage image{make_image(300, true)};

    rig.run(image);
    ASSERT_EQ(rig.env.reports.size(), 1u);
    EXPECT_EQ(rig.env.reports[0], "OTA OK: rebooting");
    ASSERT_EQ(rig.env.flushes_after.size(), 1u);
    EXPECT_EQ(rig.env.flushes_after[0], 1u);
}

TEST(OtaUpdaterTest, FeedsTheWatchdogPerPage)
{
    Rig rig;
    FakeImage image{make_image(100 * kFlashPageSize, true)};

    rig.run(image);
    // At least once per page written and once per page verified.
    EXPECT_GE(rig.env.feeds, 200);
}

TEST(OtaUpdaterTest, ErasesNorFlashFirst)
{
    Rig rig{/*nor=*/true};
    // Leave junk in B: programming over it without an erase would corrupt.
    std::memset(&rig.device.mem[kPartB.offset], 0x5A, kPartB.size);
    std::vector<uint8_t> img = make_image(3 * kFlashSectorSize + 1, true);
    FakeImage image{img};

    EXPECT_EQ(rig.run(image), OtaResult::RebootingIntoUpdate);
    EXPECT_TRUE(rig.b_holds(img));
    std::vector<uint32_t> want = {kPartB.offset,
                                  kPartB.offset + kFlashSectorSize,
                                  kPartB.offset + 2 * kFlashSectorSize,
                                  kPartB.offset + 3 * kFlashSectorSize};
    EXPECT_EQ(rig.device.erased_sectors, want);
}

TEST(OtaUpdaterTest, ShortSourceReadsStillFillWholePages)
{
    // A short read must not advance the write: on NOR flash the next page
    // would overlap the last and re-program it without an erase.
    Rig rig{/*nor=*/true};
    std::vector<uint8_t> img = make_image(5000, true);
    FakeImage image{img};
    image.max_chunk = 100;

    EXPECT_EQ(rig.run(image), OtaResult::RebootingIntoUpdate);
    EXPECT_TRUE(rig.b_holds(img));
}

TEST(OtaUpdaterTest, OnBRebootsToAWithTheRequest)
{
    Rig rig;
    rig.bootrom.info.partition = 1;
    FakeImage image{make_image(300, true)};

    EXPECT_EQ(rig.run(image, 0x5746 /* "FW" */), OtaResult::RebootingToA);
    EXPECT_EQ(rig.bootrom.normal_reboots, 1);
    EXPECT_EQ(rig.bootrom.update_reboots, 0);
    EXPECT_EQ(rig.bootrom.last_p0, kResumeMagic);
    EXPECT_EQ(rig.bootrom.last_p1, 0x5746u);
    // Long enough for the report to go out before the reset.
    EXPECT_EQ(rig.bootrom.last_delay_ms, kRebootDelayMs);
    EXPECT_FALSE(image.released);
    ASSERT_EQ(rig.env.reports.size(), 1u);
    EXPECT_EQ(rig.env.reports[0], to_string(OtaResult::RebootingToA));

    // A comes up and finds the handover.
    BootInfo on_a{0, {rig.bootrom.last_p0, rig.bootrom.last_p1}};
    EXPECT_EQ(resume_token_from(on_a), 0x5746u);
}

TEST(OtaUpdaterTest, OrdinaryBootIsNotAResume)
{
    EXPECT_FALSE(resume_token_from(BootInfo{0, {0, 0}}).has_value());
    EXPECT_FALSE(resume_token_from(BootInfo{0, {1234, 5}}).has_value());
}

// Every way to fail must leave the satellite where it is: no reboot.
struct FailureCase
{
    const char *name;
    void (*setup)(Rig &, FakeImage &);
    size_t image_len;
    bool tbyb;
    OtaResult expected;
};

class OtaFailureTest : public ::testing::TestWithParam<FailureCase>
{};

TEST_P(OtaFailureTest, StaysPutAndSaysWhy)
{
    const FailureCase &c = GetParam();
    Rig rig;
    FakeImage image{make_image(c.image_len, c.tbyb)};
    c.setup(rig, image);

    EXPECT_EQ(rig.run(image), c.expected);
    EXPECT_EQ(rig.bootrom.normal_reboots, 0);
    EXPECT_EQ(rig.bootrom.update_reboots, 0);
    EXPECT_FALSE(image.released);
    EXPECT_TRUE(b_is_unbootable(rig.device));
    ASSERT_EQ(rig.env.reports.size(), 1u);
    EXPECT_EQ(rig.env.reports.back(), to_string(c.expected));
}

INSTANTIATE_TEST_SUITE_P(
    Failures, OtaFailureTest,
    ::testing::Values(
        FailureCase{"BootInfo",
                    [](Rig &r, FakeImage &) { r.bootrom.boot_info_ok = false; },
                    300, true, OtaResult::BootInfoFailed},
        FailureCase{"NoPartition",
                    [](Rig &r, FakeImage &) { r.bootrom.info.partition = -1; },
                    300, true, OtaResult::NotPartitioned},
        FailureCase{"Unpaired",
                    [](Rig &r, FakeImage &) { r.bootrom.linked = false; }, 300,
                    true, OtaResult::NoBPartition},
        FailureCase{"NeitherAnANorAB",
                    [](Rig &r, FakeImage &) { r.bootrom.info.partition = 2; },
                    300, true, OtaResult::NoBPartition},
        FailureCase{"MisalignedB",
                    [](Rig &r, FakeImage &) {
                        r.bootrom.partitions[1] = {kPartB.offset + 256,
                                                   kPartB.size};
                    },
                    300, true, OtaResult::PartitionTableFailed},
        FailureCase{"PartialSectorB",
                    [](Rig &r, FakeImage &) {
                        r.bootrom.partitions[1] = {kPartB.offset,
                                                   kPartB.size - 256};
                    },
                    300, true, OtaResult::PartitionTableFailed},
        FailureCase{"PartitionTable",
                    [](Rig &r, FakeImage &) { r.bootrom.table_ok = false; },
                    300, true, OtaResult::PartitionTableFailed},
        FailureCase{"Empty", [](Rig &, FakeImage &) {}, 0, true,
                    OtaResult::EmptyImage},
        FailureCase{"TooLarge", [](Rig &, FakeImage &) {}, kPartB.size + 1,
                    true, OtaResult::ImageTooLarge},
        FailureCase{"SourceRead",
                    [](Rig &, FakeImage &i) { i.fail_reads = true; }, 300, true,
                    OtaResult::SourceReadFailed},
        FailureCase{"Write",
                    [](Rig &r, FakeImage &) { r.device.fail_writes = true; },
                    300, true, OtaResult::WriteFailed},
        FailureCase{"VerifyRead",
                    [](Rig &r, FakeImage &) { r.device.fail_reads = true; },
                    300, true, OtaResult::VerifyReadFailed},
        FailureCase{"Corrupted",
                    [](Rig &r, FakeImage &) { r.device.corrupt_writes = true; },
                    300, true, OtaResult::VerifyMismatch},
        FailureCase{"NotTbyb", [](Rig &, FakeImage &) {}, 300, false,
                    OtaResult::NotTbyb}),
    [](const ::testing::TestParamInfo<FailureCase> &info) {
        return std::string(info.param.name);
    });

TEST(OtaUpdaterTest, AFailedRebootKeepsTheImageAndClaimsNoSuccess)
{
    Rig rig;
    rig.bootrom.reboot_ok = false;
    FakeImage image{make_image(300, true)};

    EXPECT_EQ(rig.run(image), OtaResult::RebootFailed);
    EXPECT_FALSE(image.released);
    ASSERT_EQ(rig.env.reports.size(), 1u);
    EXPECT_EQ(rig.env.reports[0], "OTA ERR: reboot failed");
}

TEST(OtaUpdaterTest, FailedRebootToAIsNotReportedAsRebooting)
{
    Rig rig;
    rig.bootrom.info.partition = 1;
    rig.bootrom.reboot_ok = false;
    FakeImage image{make_image(300, true)};

    EXPECT_EQ(rig.run(image), OtaResult::RebootFailed);
    ASSERT_EQ(rig.env.reports.size(), 1u);
    EXPECT_EQ(rig.env.reports[0], "OTA ERR: reboot failed");
}

// An update that dies partway must not leave the previous image's header,
// or the new one's, where the bootrom would find it.
class OtaPartialWriteTest : public ::testing::TestWithParam<bool>
{};

TEST_P(OtaPartialWriteTest, LeavesNothingBootableInB)
{
    Rig rig{/*nor=*/GetParam()};
    FakeImage previous{make_image(20000, true)};
    ASSERT_EQ(rig.run(previous), OtaResult::RebootingIntoUpdate);
    ASSERT_FALSE(b_is_unbootable(rig.device));

    FakeImage next{make_image(20000, true)};
    next.fail_at = 10000;
    EXPECT_EQ(rig.run(next), OtaResult::SourceReadFailed);
    EXPECT_TRUE(b_is_unbootable(rig.device));
}

TEST_P(OtaPartialWriteTest, ARefusedImageIsNotLeftInB)
{
    Rig rig{/*nor=*/GetParam()};
    FakeImage image{make_image(20000, false)};

    EXPECT_EQ(rig.run(image), OtaResult::NotTbyb);
    EXPECT_TRUE(b_is_unbootable(rig.device));
}

INSTANTIATE_TEST_SUITE_P(Devices, OtaPartialWriteTest, ::testing::Bool(),
                         [](const ::testing::TestParamInfo<bool> &info) {
                             return std::string(info.param ? "Nor" : "Mram");
                         });

} // namespace
