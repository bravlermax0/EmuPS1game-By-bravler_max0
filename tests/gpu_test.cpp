#include "gpu.hpp"
#include "hardware.hpp"
#include "memory.hpp"

#include <cstdio>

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

}  // namespace
}  // namespace emups1

using namespace emups1;

static void test_fill() {
    GPU gpu;
    gpu.write_gp0(0x020000FFu);  // fill with red (R byte in LSB)
    gpu.write_gp0(0x00000000u);  // x=0, y=0
    gpu.write_gp0(0x00040004u);  // w=4, h=4
    bool all_red = true;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            if (gpu.vram[y * GPU::kVramW + x] != 0x001Fu) {
                all_red = false;
            }
        }
    }
    expect(all_red, "fill_rect writes color");
    expect(gpu.vram[4 * GPU::kVramW + 4] != 0x001Fu, "fill_rect bounds respected");
}

static void test_cpu_to_vram() {
    GPU gpu;
    gpu.write_gp0(0xA0000000u);
    gpu.write_gp0(0x00100000u);  // x=0, y=16
    gpu.write_gp0(0x00010002u);  // w=2, h=1
    gpu.write_gp0(0xAAAABBBBu);
    expect(gpu.vram[16 * GPU::kVramW + 0] == 0xBBBBu &&
               gpu.vram[16 * GPU::kVramW + 1] == 0xAAAAu,
           "cpu_to_vram uploads 15-bit pixels");
    expect(!gpu.xfer_active(), "cpu_to_vram transfer completes");
}

static void test_display_config() {
    GPU gpu;
    gpu.write_gp1(0x03000001u);  // bit0=1: display off
    expect(!gpu.display_on, "gp1(03) disables display");
    gpu.write_gp1(0x03000000u);
    expect(gpu.display_on, "gp1(03) enables display");
    gpu.write_gp1(0x05008040u);  // x=64 (bits 0-9), y=32 (bits 10-18)
    expect(gpu.disp_x == 64 && gpu.disp_y == 32, "gp1(05) sets display origin");
    gpu.write_gp1(0x08000000u);  // 320x240 NTSC
    expect(gpu.disp_w == 320 && gpu.disp_h == 240, "gp1(08) mode 0 = 320x240");
}

static void test_status_bits() {
    GPU gpu;
    const uint32_t status = gpu.read_status();
    expect((status & (1u << 26)) != 0, "status ready-to-send-vram bit");
    expect((status & (1u << 25)) != 0, "status ready-to-receive-dma bit");
}

static void test_triangle() {
    GPU gpu;
    gpu.write_gp1(0xE5000000u);  // draw offset 0,0 (default)
    // Opaque monochrome triangle (0x20), white, vertices (10,10) (30,10) (10,30)
    gpu.write_gp0(0x20FFFFFFu);
    gpu.write_gp0(0x000A000Au);
    gpu.write_gp0(0x001E000Au);
    gpu.write_gp0(0x000A001Eu);
    expect(gpu.vram[10 * GPU::kVramW + 10] == 0xFFFFu, "triangle vertex drawn");
    expect(gpu.vram[12 * GPU::kVramW + 12] == 0xFFFFu, "triangle interior drawn");
    expect(gpu.vram[30 * GPU::kVramW + 30] == 0x0000u, "triangle exterior untouched");
}

static void test_vram_to_vram() {
    GPU gpu;
    // Upload 2x1 pixels at (0,0), then copy to (8,8)
    gpu.write_gp0(0xA0000000u);
    gpu.write_gp0(0x00000000u);
    gpu.write_gp0(0x00010002u);  // w=2, h=1
    gpu.write_gp0(0x12345678u);
    gpu.write_gp0(0x80000000u);
    gpu.write_gp0(0x00000000u);  // src 0,0
    gpu.write_gp0(0x00080008u);  // dst 8,8
    gpu.write_gp0(0x00010002u);  // w=2, h=1
    expect(gpu.vram[8 * GPU::kVramW + 8] == 0x5678u &&
               gpu.vram[8 * GPU::kVramW + 9] == 0x1234u,
           "vram_to_vram copies pixels");
}

static void test_dma_linked_list() {
    Memory mem;
    Hardware hw;
    GPU gpu;
    hw.mem = &mem;
    hw.gpu = &gpu;

    const uint32_t base = 0x1000u;
    // Header: 3 payload words (fill cmd + xy + wh), next = terminator 0xFFFFFF
    mem.write32(base, (3u << 24) | 0xFFFFFFu);
    // Fill command: color red, 2x2 at (4,4)
    mem.write32(base + 4, 0x020000FFu);
    mem.write32(base + 8, 0x00040004u);
    mem.write32(base + 12, 0x00020002u);

    hw.channels[2].madr = base;
    hw.channels[2].bcr = 0;
    hw.channels[2].chcr = (1u << 24) | (2u << 9) | 1u;
    hw.dpcr = 0x0FFFFFFFu;  // all channels enabled (bit3 of each nibble)
    hw.process_dma();

    expect(gpu.vram[4 * GPU::kVramW + 4] == 0x001Fu,
           "dma linked list executes gp0 commands");
    expect((hw.channels[2].chcr & (1u << 24)) == 0, "dma chcr start bit cleared");
    expect((hw.dicr & (1u << 10)) != 0, "dma completion flag set");
}

static void test_otc() {
    Memory mem;
    Hardware hw;
    hw.mem = &mem;
    hw.channels[6].madr = 0x1000u;
    hw.channels[6].bcr = 4;
    hw.channels[6].chcr = (1u << 24) | (1u << 10);
    hw.dpcr = (0x7u << 24) | (1u << 27);  // ch6: priority 7, enabled
    hw.process_dma();
    expect(mem.read32(0x1000u) == 0x0FFCu, "otc first entry points back 4");
    expect(mem.read32(0x0FF4u) == 0xFFFFFFu, "otc last entry is terminator");
}

static void test_timers_and_irq() {
    Memory mem;
    Hardware hw;
    hw.mem = &mem;
    hw.timers[0].target = 100;
    hw.timers[0].ctrl = 0x0130u;  // sysclk, irq on target
    hw.io_write32(0x1F801074u, 1u << 4);
    hw.tick(3000);  // value += 3000/6+1 = 501 >= 100
    expect((hw.i_stat & (1u << 4)) != 0, "timer0 raises irq bit 4");
    hw.io_write32(0x1F801070u, ~(1u << 4));
    expect((hw.i_stat & (1u << 4)) == 0, "i_stat write acknowledges irq");
}

static void test_end_frame() {
    Memory mem;
    Hardware hw;
    GPU gpu;
    hw.mem = &mem;
    hw.gpu = &gpu;
    hw.io_write32(0x1F801074u, 3u);
    hw.end_frame();
    expect((hw.i_stat & 1u) != 0, "end_frame raises vblank irq");
}

int main() {
    test_fill();
    test_cpu_to_vram();
    test_display_config();
    test_status_bits();
    test_triangle();
    test_vram_to_vram();
    test_dma_linked_list();
    test_otc();
    test_timers_and_irq();
    test_end_frame();
    if (g_failures == 0) {
        std::printf("gpu_test: all tests passed\n");
        return 0;
    }
    std::printf("gpu_test: %d test(s) failed\n", g_failures);
    return 1;
}
