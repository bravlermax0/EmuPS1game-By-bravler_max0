#include "emulator.hpp"

namespace emups1 {

namespace {

constexpr uint32_t kCyclesPerFrame = 564480u;  // ~33.8688 MHz / 60 Hz
constexpr int kSlicesPerFrame = 4;

}  // namespace

Emulator::Emulator() {
    mem.hardware = &hw;
    hw.mem = &mem;
    hw.gpu = &gpu;
    cpu.i_stat_ptr = &hw.i_stat;
    cpu.i_mask_ptr = &hw.i_mask;
}

bool Emulator::load_bios(const std::string& path) {
    if (!mem.load_bios_file(path)) {
        return false;
    }
    bios_path_used = path;
    bios_loaded_ = true;
    reset();
    return true;
}

void Emulator::reset() {
    cpu.reset();
    gpu.reset();
    hw.i_stat = 0;
    hw.i_mask = 0;
    hw.dpcr = 0x07654321u;
    hw.dicr = 0;
    for (auto& ch : hw.channels) {
        ch = Hardware::Channel{};
    }
    for (auto& tm : hw.timers) {
        tm = Hardware::Timer{};
    }
    running = false;
}

void Emulator::run(uint64_t instructions) {
    if (!bios_loaded_) {
        return;
    }
    running = true;
    cpu.run(instructions);
    running = !cpu.halted;
}

void Emulator::frame() {
    if (!bios_loaded_) {
        return;
    }
    running = true;
    const uint32_t per_slice = kCyclesPerFrame / kSlicesPerFrame;
    for (int i = 0; i < kSlicesPerFrame && !cpu.halted; ++i) {
        cpu.run(per_slice);
        hw.tick(per_slice);
        hw.process_dma();
    }
    hw.end_frame();
    running = !cpu.halted;
}

}  // namespace emups1
