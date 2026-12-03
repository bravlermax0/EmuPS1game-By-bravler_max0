#include "cdrom.hpp"
#include "disc.hpp"
#include "hardware.hpp"
#include "memory.hpp"

#include <cstdio>
#include <cstring>

namespace emups1 {
namespace {

int g_failures = 0;

void expect(bool cond, const char* name) {
    if (cond) {
        std::printf("PASS: %s\n", name);
    } else {
        std::printf("FAIL: %s\n", name);
        ++g_failures;
    }
}

constexpr uint32_t kSectors = 200;

void make_disc_image(const char* bin_path) {
    std::FILE* f = std::fopen(bin_path, "wb");
    uint8_t raw[Disc::kRawSector];
    for (uint32_t j = 0; j < kSectors; ++j) {
        std::memset(raw, 0, sizeof(raw));
        raw[0] = 0x00;
        std::memset(raw + 1, 0xFF, 10);
        raw[11] = 0x00;
        uint8_t mm, ss, ff;
        Disc::lba_to_msf(j - 150, mm, ss, ff);
        raw[12] = mm;
        raw[13] = ss;
        raw[14] = ff;
        raw[15] = 0x02;
        std::memset(raw + Disc::kDataOffset, static_cast<int>(j & 0xFFu), Disc::kUserSize);
        std::fwrite(raw, 1, sizeof(raw), f);
    }
    std::fclose(f);
}

void make_cue(const char* cue_path, const char* bin_name) {
    std::FILE* f = std::fopen(cue_path, "wb");
    std::fprintf(f, "FILE \"%s\" BINARY\r\n", bin_name);
    std::fprintf(f, "  TRACK 01 MODE2/2352\r\n");
    std::fprintf(f, "    INDEX 01 00:02:00\r\n");
    std::fprintf(f, "  TRACK 02 AUDIO\r\n");
    std::fprintf(f, "    INDEX 00 00:04:00\r\n");
    std::fprintf(f, "    INDEX 01 00:04:00\r\n");
    std::fclose(f);
}

// --- CD-ROM protocol helpers (real port mapping) ---

void param(CDROM& cdr, uint8_t value) {
    cdr.write_reg(0, 0x00);  // index 0
    cdr.write_reg(1, value); // parameter FIFO
}

void cmd(CDROM& cdr, uint8_t value) {
    cdr.write_reg(0, 0x01);  // index 1
    cdr.write_reg(1, value); // command
}

void ack(CDROM& cdr, uint8_t flags) { cdr.write_reg(3, static_cast<uint8_t>(0x80 | flags)); }

void ack_all(CDROM& cdr) { ack(cdr, 0x1F); }

void drain(CDROM& cdr) {
    while ((cdr.read_reg(0) & 0x20) != 0) {
        cdr.read_reg(1);
    }
}

}  // namespace
}  // namespace emups1

using namespace emups1;

int main() {
    const char* bin_path = "emups1_disc_test.bin";
    const char* cue_path = "emups1_disc_test.cue";
    make_disc_image(bin_path);
    make_cue(cue_path, bin_path);

    Disc disc;
    expect(disc.open(cue_path), "cue image opens");
    expect(disc.first_track() == 1 && disc.last_track() == 2, "cue parses track count");

    uint8_t mm = 0, ss = 0, ff = 0;
    disc.track_msf(1, mm, ss, ff);
    expect(mm == 0 && ss == 2 && ff == 0, "track 1 starts at 00:02:00");
    disc.track_msf(2, mm, ss, ff);
    expect(mm == 0 && ss == 4 && ff == 0, "track 2 starts at 00:04:00");

    uint8_t user[Disc::kUserSize];
    disc.read_user(0, user);
    expect(user[0] == 150 && user[2047] == 150, "lba 0 maps to file sector 150");
    disc.read_user(4, user);
    expect(user[0] == 154 && user[100] == 154, "lba 4 user data correct");

    uint8_t raw[Disc::kRawSector];
    disc.read_raw(4, raw);
    expect(raw[12] == 0 && raw[13] == 2 && raw[14] == 4 && raw[15] == 2,
           "raw sector header msf/mode");

    Hardware hw;
    CDROM cdr;
    Memory mem;
    hw.mem = &mem;
    hw.cdrom = &cdr;
    cdr.hw = &hw;
    cdr.disc = &disc;

    cmd(cdr, 0x01);  // Getstat
    expect(cdr.read_reg(1) == 0x02, "getstat response");
    expect((cdr.read_reg(3) & 0x1F) == 0x04, "getstat raises INT3");
    ack_all(cdr);
    expect((cdr.read_reg(3) & 0x1F) == 0x00, "interrupt ack clears flags");

    param(cdr, 0x00);
    param(cdr, 0x02);
    param(cdr, 0x04);
    cmd(cdr, 0x02);  // Setloc
    expect((cdr.read_reg(3) & 0x1F) == 0x04, "setloc ack INT3");

    cmd(cdr, 0x06);  // ReadN
    cdr.tick(8000);
    expect((cdr.read_reg(3) & 0x1F) == 0x05, "ReadN delivers INT1");
    expect((cdr.read_reg(0) & 0x40) != 0, "data fifo not empty");
    expect(cdr.read_reg(2) == 154, "sector data byte matches image");

    hw.channels[3].madr = 0x2000;
    hw.channels[3].bcr = 512;
    hw.channels[3].chcr = (1u << 24);  // device -> RAM, trigger
    hw.dpcr |= 1u << 15;
    hw.process_dma();
    expect(mem.read32(0x2000) == 0x9A9A9A9Au, "cdrom dma fills ram with sector data");

    drain(cdr);
    ack_all(cdr);
    cmd(cdr, 0x09);  // Pause: stop reading before GetID, like the BIOS does
    ack_all(cdr);
    cdr.tick(1);
    drain(cdr);
    ack_all(cdr);
    cmd(cdr, 0x1A);  // GetID
    expect((cdr.read_reg(3) & 0x1F) == (0x04 | 0x10), "getid raises INT3+INT5");
    expect(cdr.read_reg(1) == 0x02, "getid first response is stat");
    ack(cdr, 0x04);  // BIOS-style: ack INT3, keep INT5
    expect((cdr.read_reg(3) & 0x1F) == 0x10, "getid INT5 pending after ack");
    expect(cdr.read_reg(1) == 0x02, "getid r1 byte0");
    cdr.read_reg(1);
    cdr.read_reg(1);
    cdr.read_reg(1);
    expect(cdr.read_reg(1) == 0x20, "getid region string starts with ' for'");
    cdr.read_reg(1);
    cdr.read_reg(1);
    cdr.read_reg(1);  // 'r' ends first INT5 response
    ack(cdr, 0x10);
    expect(cdr.read_reg(1) == 0x20, "getid second response ' U/C'");

    drain(cdr);
    ack_all(cdr);
    cmd(cdr, 0x13);  // GetTN
    expect(cdr.read_reg(1) == 0x02 && cdr.read_reg(1) == 0x01 && cdr.read_reg(1) == 0x02,
           "gettn first=1 last=2 in bcd");

    drain(cdr);
    ack_all(cdr);
    param(cdr, 0x02);
    cmd(cdr, 0x14);  // GetTD
    expect(cdr.read_reg(1) == 0x02 && cdr.read_reg(1) == 0x00 && cdr.read_reg(1) == 0x04,
           "gettd track 2 = 00:04");

    drain(cdr);
    ack_all(cdr);
    cmd(cdr, 0x09);  // Pause
    ack_all(cdr);
    cdr.tick(1);
    expect((cdr.read_reg(3) & 0x1F) == 0x02, "pause sends delayed INT2");

    ack_all(cdr);
    cmd(cdr, 0x99);
    expect((cdr.read_reg(3) & 0x1F) == 0x10, "unknown command raises INT5 error");

    std::remove(bin_path);
    std::remove(cue_path);

    if (g_failures == 0) {
        std::printf("disc_test: all tests passed\n");
        return 0;
    }
    std::printf("disc_test: %d test(s) failed\n", g_failures);
    return 1;
}
