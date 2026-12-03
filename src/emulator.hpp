#pragma once

#include <string>

#include "cdrom.hpp"
#include "controllers.hpp"
#include "cpu.hpp"
#include "disc.hpp"
#include "gpu.hpp"
#include "hardware.hpp"
#include "mdec.hpp"
#include "memory.hpp"
#include "spu.hpp"

namespace emups1 {

class Emulator {
public:
    Emulator();

    Memory mem;
    CPU cpu{mem};
    GPU gpu;
    Hardware hw;
    CDROM cdrom;
    MDEC mdec;
    SPU spu;
    Controllers pads;
    Disc disc;
    bool running = false;
    std::string bios_path_used;

    bool load_bios(const std::string& path);
    bool bios_loaded() const { return bios_loaded_; }
    bool load_disc(const std::string& path);
    bool disc_loaded() const { return disc_loaded_; }
    void reset();
    void run(uint64_t instructions);
    void frame();

private:
    bool bios_loaded_ = false;
    bool disc_loaded_ = false;
};

}  // namespace emups1
