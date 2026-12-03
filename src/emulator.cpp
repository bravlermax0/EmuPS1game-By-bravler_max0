#include "emulator.hpp"

namespace emups1 {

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

}  // namespace emups1
