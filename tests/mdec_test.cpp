#include "mdec.hpp"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdint>

using emups1::MDEC;

static void write_command(MDEC& mdec, uint32_t cmd, uint32_t depth, uint32_t words) {
    mdec.write_data((cmd << 29) | (depth << 27) | (words & 0xFFFFu));
}

static void upload_quant(MDEC& mdec, uint8_t value) {
    write_command(mdec, 2, 0, 17);  // bit0 set: upload both tables (32 words)
    for (int i = 0; i < 32; ++i) {
        const uint32_t w = value | (value << 8) | (value << 16) | (value << 24);
        mdec.write_data(w);
    }
}

// One flat block: DC halfword (q_scale=1, val) + EOB. Six blocks per macroblock.
static void feed_flat_macroblock(MDEC& mdec, int16_t yval, int16_t crval, int16_t cbval,
                                 uint32_t depth) {
    auto half = [](int16_t val) {
        return static_cast<uint16_t>((1u << 10) | (static_cast<uint32_t>(val) & 0x3FFu));
    };
    write_command(mdec, 1, depth, 6);
    const uint16_t blocks[6] = {
        static_cast<uint16_t>(half(crval)), static_cast<uint16_t>(half(cbval)),
        static_cast<uint16_t>(half(yval)), static_cast<uint16_t>(half(yval)),
        static_cast<uint16_t>(half(yval)), static_cast<uint16_t>(half(yval)),
    };
    for (int i = 0; i < 6; ++i) {
        mdec.write_data(blocks[i] | (0xFE00u << 16));
    }
}

static void test_decode_15bpp() {
    MDEC mdec;
    mdec.reset();
    assert((mdec.read_status() & (1u << 31)) != 0);  // data-out empty

    upload_quant(mdec, 16);
    feed_flat_macroblock(mdec, 32, 0, 0, 3);  // depth 3 = 15bpp

    // Y = round(32*16/8) = 64 -> RGB = 64+128 = 192 = 0xC0
    // 5-bit: min((192+4)>>3, 31) = 24
    // pixel15 = 24 | 24<<5 | 24<<10 = 0x6318
    const uint32_t expected = 0x63186318u;
    for (int i = 0; i < 128; ++i) {
        assert(mdec.read_data() == expected);
    }
    assert((mdec.read_status() & (1u << 31)) != 0);  // drained
}

static void test_decode_24bpp() {
    MDEC mdec;
    mdec.reset();
    upload_quant(mdec, 16);
    feed_flat_macroblock(mdec, 32, 0, 0, 2);  // depth 2 = 24bpp

    for (int i = 0; i < 192; ++i) {
        assert(mdec.read_data() == 0xC0C0C0C0u);
    }
    assert((mdec.read_status() & (1u << 31)) != 0);
}

static void test_chroma_tint() {
    MDEC mdec;
    mdec.reset();
    upload_quant(mdec, 16);
    // Chroma DC levels: cr = -32*16/8 = -64, cb = +64; Y = 32*16/8 = 64.
    // R = 64 + (359*-64 + 0x80) >> 8 = 64 - 90 = -26 -> clamp -> 102
    // B = 64 + (454*64 + 0x80) >> 8 = 64 + 57 = 121 -> 249
    // G = 64 + (((-88*64) & ~0x1F) + ((-183*-64) & ~0x07) + 0x80) >> 8
    //   = 64 + (-5632 + 11712 + 128) >> 8 = 64 + 24 = 88 -> 216
    feed_flat_macroblock(mdec, 32, -32, 32, 3);

    auto to5 = [](uint32_t c) { return std::min(((c) + 4) >> 3, 0x1Fu); };
    const uint32_t r = to5(102), g = to5(216), b = to5(249);
    const uint32_t px = r | (g << 5) | (b << 10);
    const uint32_t expected = px | (px << 16);
    for (int i = 0; i < 128; ++i) {
        assert(mdec.read_data() == expected);
    }
}

static void test_status_and_control() {
    MDEC mdec;
    mdec.reset();
    mdec.write_control(1u << 30 | 1u << 29);
    assert(mdec.dma_in_request() == false);
    assert(mdec.dma_out_request() == false);

    upload_quant(mdec, 16);
    feed_flat_macroblock(mdec, 32, 0, 0, 3);
    assert(mdec.dma_out_request() == true);
    assert(mdec.dma_in_request() == false);
    mdec.read_data();
    assert(mdec.dma_out_request() == true);
    for (int i = 1; i < 128; ++i) mdec.read_data();
    assert(mdec.dma_out_request() == false);

    mdec.write_control(1u << 31);  // soft reset keeps DMA enables
    assert(mdec.dma_in_request() == false);
}

static void test_reset() {
    MDEC mdec;
    mdec.reset();
    mdec.write_control(1u << 29);  // enable DMA out
    upload_quant(mdec, 16);
    feed_flat_macroblock(mdec, 32, 0, 0, 3);
    assert(mdec.dma_out_request());
    mdec.write_control(1u << 31);
    assert((mdec.read_status() & (1u << 31)) != 0);
}

int main() {
    test_decode_15bpp();
    test_decode_24bpp();
    test_chroma_tint();
    test_status_and_control();
    test_reset();
    std::printf("mdec_test: all tests passed\n");
    return 0;
}
