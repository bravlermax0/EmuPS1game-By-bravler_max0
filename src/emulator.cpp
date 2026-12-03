#include "emulator.hpp"

#include "log.hpp"

namespace emups1 {

namespace {

constexpr uint32_t kCyclesPerFrame = 564480u;  // ~33.8688 MHz / 60 Hz
constexpr int kSlicesPerFrame = 4;

}  // namespace

Emulator::Emulator() {
    mem.hardware = &hw;
    hw.mem = &mem;
    hw.gpu = &gpu;
    hw.cdrom = &cdrom;
    hw.mdec = &mdec;
    hw.spu = &spu;
    hw.pads = &pads;
    pads.hw = &hw;
    cdrom.hw = &hw;
    cdrom.disc = &disc;
    cpu.i_stat_ptr = &hw.i_stat;
    cpu.i_mask_ptr = &hw.i_mask;
}

bool Emulator::load_bios(const std::string& path) {
    if (!mem.load_bios_file(path)) {
        LOG_ERROR("EMU", "failed to load BIOS from %s", path.c_str());
        return false;
    }
    bios_path_used = path;
    bios_loaded_ = true;
    LOG_INFO("EMU", "BIOS loaded from %s", path.c_str());
    reset();
    return true;
}

bool Emulator::load_disc(const std::string& path) {
    if (!disc.open(path)) {
        LOG_ERROR("EMU", "failed to open disc image %s", path.c_str());
        return false;
    }
    disc_loaded_ = true;
    cdrom.reset();
    LOG_INFO("EMU", "disc loaded: %s", path.c_str());
    return true;
}

void Emulator::reset() {
    cpu.reset();
    gpu.reset();
    cdrom.reset();
    spu.reset();
    pads.reset();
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
        LOG_WARN("EMU", "run requested without BIOS");
        return;
    }
    running = true;
    cpu.run(instructions);
    running = !cpu.halted;
    if (cpu.halted) {
        LOG_WARN("EMU", "CPU halted (unhandled state)");
    }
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
