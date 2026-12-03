#pragma once

#include <string>

#include "cpu.hpp"
#include "memory.hpp"

namespace emups1 {

class Emulator {
public:
    Memory mem;
    CPU cpu{mem};
    bool running = false;
    std::string bios_path_used;

    bool load_bios(const std::string& path);
    bool bios_loaded() const { return bios_loaded_; }
    void reset();
    void run(uint64_t instructions);

private:
    bool bios_loaded_ = false;
};

}  // namespace emups1
