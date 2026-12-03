#include "spu.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace emups1;

int main() {
    SPU spu;

    // Muted without control enable
    {
        int16_t buf[64] = {};
        spu.generate_samples(buf, 16);
        for (int i = 0; i < 32; ++i) {
            assert(buf[i] == 0);
        }
    }

    // Enable SPU, set voice 0 registers
    spu.write16(0x1F801DAA, 0xC000);  // enable + unmute
    spu.write16(0x1F801C00, 0x3FFF);  // vol left
    spu.write16(0x1F801C02, 0x3FFF);  // vol right
    spu.write16(0x1F801C04, 0x1000);  // pitch 1.0
    spu.write16(0x1F801C06, 0x0000);  // start addr 0 (units of 8 bytes -> 0)
    spu.write16(0x1F801C08, 0x7F0F);  // ADSR1: attack fastest, sustain level max
    spu.write16(0x1F801C0A, 0x0000);  // ADSR2: sustain rising slowest
    spu.write16(0x1F801D80, 0x7FFF);  // main vol L
    spu.write16(0x1F801D82, 0x7FFF);  // main vol R

    // Program one ADPCM block via the DMA-like path: filter 0, shift 12,
    // samples alternating +7/-7 nibbles, no loop flags (repeats start).
    spu.write16(0x1F801DA6, 0x0000);  // transfer addr 0
    const uint8_t block[16] = {
        0x00,  // flags
        0x00,  // shift 0, filter 0
        0x78, 0x87, 0x78, 0x87, 0x78, 0x87, 0x78, 0x87,
        0x78, 0x87, 0x78, 0x87, 0x78, 0x87,
    };
    for (int i = 0; i < 16; i += 4) {
        const uint32_t w = static_cast<uint32_t>(block[i]) |
                           (static_cast<uint32_t>(block[i + 1]) << 8) |
                           (static_cast<uint32_t>(block[i + 2]) << 16) |
                           (static_cast<uint32_t>(block[i + 3]) << 24);
        spu.dma_write_word(w);
    }
    // duplicate the block so the voice can keep playing
    for (int i = 0; i < 16; i += 4) {
        const uint32_t w = static_cast<uint32_t>(block[i]) |
                           (static_cast<uint32_t>(block[i + 1]) << 8) |
                           (static_cast<uint32_t>(block[i + 2]) << 16) |
                           (static_cast<uint32_t>(block[i + 3]) << 24);
        spu.dma_write_word(w);
    }

    // Key on voice 0
    spu.write16(0x1F801D88, 0x0001);

    int16_t buf[288];
    bool non_zero = false;
    spu.generate_samples(buf, 144);
    for (int i = 0; i < 288; ++i) {
        if (buf[i] != 0) {
            non_zero = true;
            break;
        }
    }
    assert(non_zero);

    // Key off: with release rate 0 the voice decays slowly; force fast release
    spu.write16(0x1F801C0A, 0x0F00);  // release rate 15 -> fast decay
    spu.write16(0x1F801D94, 0x0001);
    spu.generate_samples(buf, 144);
    for (int f = 0; f < 144; ++f) {
        spu.generate_samples(buf, 1);
    }
    int16_t tail[32] = {};
    spu.generate_samples(tail, 8);
    for (int i = 0; i < 16; ++i) {
        assert(tail[i] == 0);
    }

    // Control disable mutes output
    spu.write16(0x1F801DAA, 0x4000);
    int16_t muted[16] = {};
    spu.generate_samples(muted, 8);
    for (int i = 0; i < 16; ++i) {
        assert(muted[i] == 0);
    }

    // Register round-trips
    spu.write16(0x1F801DAA, 0xC000);
    assert(spu.read16(0x1F801DAA) == 0xC000);
    spu.write16(0x1F801D80, 0x1234);
    assert(spu.read16(0x1F801D80) == 0x1234);
    spu.write16(0x1F801C00, 0x3210);
    assert(spu.read16(0x1F801C00) == 0x3210);

    // DMA read/write path through transfer address register
    spu.write16(0x1F801DA6, 0x0010);  // address 0x80
    spu.dma_write_word(0xDEADBEEF);
    spu.write16(0x1F801DA6, 0x0010);
    assert(spu.dma_read_word() == 0xDEADBEEF);

    std::printf("spu_test: all tests passed\n");
    return 0;
}
