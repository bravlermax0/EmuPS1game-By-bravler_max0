#include "gte.hpp"

#include <cassert>
#include <cstdio>
#include <cstdint>

using emups1::GTE;

// RT matrix packed into ctrl[0..4]: element (r,c) = idx r*3+c, low16/high16.
static void set_rt_diag(GTE& gte, int32_t diag) {
    gte.write_ctrl(0, static_cast<uint32_t>(static_cast<uint16_t>(diag)));
    gte.write_ctrl(1, 0);
    gte.write_ctrl(2, static_cast<uint32_t>(static_cast<uint16_t>(diag)));
    gte.write_ctrl(3, 0);
    gte.write_ctrl(4, static_cast<uint32_t>(static_cast<uint16_t>(diag)));
    gte.write_ctrl(5, 0);
    gte.write_ctrl(6, 0);
    gte.write_ctrl(7, 0);
}

static void test_rtps_identity() {
    GTE gte;
    gte.reset();
    set_rt_diag(gte, 0x1000);    // RT = diag(1.0)
    gte.write_ctrl(24, 0);       // OFX
    gte.write_ctrl(25, 0);       // OFY
    gte.write_ctrl(26, 0x1000);  // H
    gte.write_ctrl(27, 0);       // DQA
    gte.write_ctrl(28, 0);       // DQB
    gte.write_data(0, 0);        // VXY0 = (0, 0)
    gte.write_data(1, 4096);     // VZ0 = 1.0

    gte.execute(0x00000001);  // RTPS, sf=0, lm=0

    assert((gte.read_ctrl(31) & 0x7FFFF000u) == 0);
    assert(gte.read_data(19) == 4096);   // SZ3
    assert(gte.read_data(14) == 0);      // SXY2 = (0, 0)
    assert(gte.read_data(12) == 0);      // SXY0 = (0, 0)
    assert(gte.read_data(24) == 0);      // MAC0 = n*DQA + DQB = 0
    assert(gte.read_data(8) == 0);       // IR0
}

static void test_rtps_projection() {
    GTE gte;
    gte.reset();
    set_rt_diag(gte, 0x1000);
    gte.write_ctrl(24, 320u << 16);  // OFX = 320 (in 1.16.16 result units)
    gte.write_ctrl(25, 240u << 16);  // OFY = 240
    gte.write_ctrl(26, 0x1000);      // H
    gte.write_ctrl(27, 0);
    gte.write_ctrl(28, 0);
    gte.write_data(0, 128 | (64u << 16));  // V0 = (128, 64)
    gte.write_data(1, 8192);               // VZ0 = 2.0

    gte.execute(0x00080001);  // RTPS, sf=1

    // IR1 = 128, IR2 = 64, SZ3 = 8192
    // n = (H*0x20000/SZ3 + 1)/2 = 32768 (0.5 in 16.16)
    // SX = (32768*128 + 320*65536) >> 16 = 384
    // SY = (32768*64 + 240*65536) >> 16 = 272
    assert((gte.read_ctrl(31) & 0x7FFFF000u) == 0);
    assert(gte.read_data(19) == 8192);
    assert(gte.read_data(14) == (384u | (272u << 16)));
    assert(gte.read_data(9) == 128);
    assert(gte.read_data(10) == 64);
}

static void test_rtpt() {
    GTE gte;
    gte.reset();
    set_rt_diag(gte, 0x1000);
    gte.write_ctrl(24, 0);
    gte.write_ctrl(25, 0);
    gte.write_ctrl(26, 0x1000);
    gte.write_ctrl(27, 0);
    gte.write_ctrl(28, 0);
    gte.write_data(0, 0);          // V0 = (0, 0)
    gte.write_data(1, 4096);       // V0.z = 1.0
    gte.write_data(2, 256);        // V1 = (256, 0)
    gte.write_data(3, 4096);       // V1.z = 1.0
    gte.write_data(4, 0);          // V2 = (0, 0)
    gte.write_data(5, 8192);       // V2.z = 2.0

    gte.execute(0x00080030);  // RTPT, sf=1

    assert((gte.read_ctrl(31) & 0x7FFFF000u) == 0);
    assert(gte.read_data(19) == 8192);        // SZ3 = 2.0
    assert(gte.read_data(14) == 0);           // SXY2 = (0, 0)
    assert(gte.read_data(13) == 256u);        // SXY1 = (256, 0)
    assert(gte.read_data(12) == 0);           // SXY0 = (0, 0)
    assert(gte.read_data(8) == 0);            // IR0 (DQA = DQB = 0)
}

static void test_mvmva() {
    GTE gte;
    gte.reset();
    set_rt_diag(gte, 0x2000);  // diag(2.0)
    gte.write_data(0, 4096);   // V0 = (1.0, 0)
    gte.write_data(1, 0);

    // MVMVA: mx=0 (RT), v=0, cv=0, sf=1, lm=0
    gte.execute(0x00080012u);

    assert(gte.read_data(9) == 8192);   // IR1 = 2.0
    assert(gte.read_data(10) == 0);
    assert(gte.read_data(11) == 0);
}

static void test_mvmva_ir_vector() {
    GTE gte;
    gte.reset();
    set_rt_diag(gte, 0x1000);  // diag(1.0)
    gte.write_data(9, 4096);   // IR = (1.0, 0.5, 0.25)
    gte.write_data(10, 2048);
    gte.write_data(11, 1024);

    // MVMVA: mx=0 (RT), v=3 (IR), cv=3 (zero), sf=1, lm=0
    gte.execute((3u << 15) | (3u << 13) | (1u << 19) | 0x12u);

    assert(gte.read_data(9) == 4096);
    assert(gte.read_data(10) == 2048);
    assert(gte.read_data(11) == 1024);
}

static void test_nclip() {
    GTE gte;
    gte.reset();
    gte.write_data(12, 0 | (100u << 16));   // SXY0 = (0, 100)
    gte.write_data(13, 100);                // SXY1 = (100, 0)
    gte.write_data(14, 0);                  // SXY2 = (0, 0)

    gte.execute(0x00000006);
    assert(static_cast<int32_t>(gte.read_data(24)) == -10000);
    assert((gte.read_ctrl(31) & 0x80000000u) == 0);
}

static void test_avsz3() {
    GTE gte;
    gte.reset();
    gte.write_data(17, 100);
    gte.write_data(18, 200);
    gte.write_data(19, 300);
    gte.write_ctrl(29, 0x555);  // ZSF3

    gte.execute(0x0000002D);
    assert(static_cast<int32_t>(gte.read_data(24)) == 600 * 0x555);
    assert(gte.read_data(7) == (600 * 0x555) >> 12);
}

static void test_sqr12() {
    GTE gte;
    gte.reset();
    gte.write_data(9, 256);    // IR1 = 256
    gte.write_data(10, 512);   // IR2 = 512
    gte.write_data(11, -256);  // IR3 = -256

    gte.execute(0x00080028);  // SQR12

    assert(gte.read_data(25) == (256 * 256) >> 12);
    assert(gte.read_data(26) == (512 * 512) >> 12);
    assert(gte.read_data(27) == (256 * 256) >> 12);
    assert(gte.read_data(9) == 16);
    assert(gte.read_data(10) == 64);
    assert(gte.read_data(11) == 16);
}

static void test_unr_divide() {
    GTE gte;
    gte.reset();
    // H / SZ3 = 4096 / 8192 -> n = 32768 (0.5 in 16.16)
    gte.write_ctrl(26, 0x1000);
    gte.write_data(0, 0);
    gte.write_data(1, 8192);
    set_rt_diag(gte, 0x1000);
    gte.execute(0x00080001);
    assert(gte.read_data(19) == 8192);

    // Division overflow: SZ3 < H/2 -> FLAG bit 17 + result 0x1FFFF
    GTE gte2;
    gte2.reset();
    gte2.write_ctrl(26, 0x1000);
    gte2.write_data(0, 0);
    gte2.write_data(1, 2048);
    set_rt_diag(gte2, 0x1000);
    gte2.execute(0x00080001);
    assert((gte2.read_ctrl(31) & (1u << 17)) != 0);
}

static void test_op() {
    GTE gte;
    gte.reset();
    gte.execute(0x0000000C);
    assert(gte.read_data(9) == 0);
}

static void test_flag_write_mask() {
    GTE gte;
    gte.reset();
    gte.write_ctrl(31, 0x12345678u);
    assert(gte.read_ctrl(31) == (0x12345678u & 0x7FFFF000u));
}

static void test_sxy_fifo() {
    GTE gte;
    gte.reset();
    // Writing SXY3 (reg 15) shifts the FIFO and sets SXY2
    gte.write_data(14, 0x11112222u);
    gte.write_data(15, 0x33334444u);
    assert(gte.read_data(14) == 0x33334444u);
    assert(gte.read_data(15) == 0x33334444u);  // SXY3 reads back SXY2
    assert(gte.read_data(13) == 0x11112222u);
}

int main() {
    test_rtps_identity();
    test_rtps_projection();
    test_rtpt();
    test_mvmva();
    test_mvmva_ir_vector();
    test_nclip();
    test_avsz3();
    test_sqr12();
    test_unr_divide();
    test_op();
    test_flag_write_mask();
    test_sxy_fifo();
    std::printf("gte_test: all tests passed\n");
    return 0;
}
