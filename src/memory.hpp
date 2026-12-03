#pragma once

#include <cstdint>
#include <string>

namespace emups1 {

class Memory {
public:
    static constexpr uint32_t kRamSize = 2u * 1024 * 1024;
    static constexpr uint32_t kBiosSize = 512u * 1024;
    static constexpr uint32_t kScratchpadSize = 1024;
    static constexpr uint32_t kIoBase = 0x1F801000u;
    static constexpr uint32_t kIoSize = 0x2000;

    uint8_t ram[kRamSize] = {};
    uint8_t bios[kBiosSize] = {};
    uint8_t scratchpad[kScratchpadSize] = {};
    uint8_t io[kIoSize] = {};

    bool load_bios_file(const std::string& path);

    uint8_t* resolve(uint32_t p);
    uint32_t read32(uint32_t addr);
    uint16_t read16(uint32_t addr);
    uint8_t read8(uint32_t addr);
    void write32(uint32_t addr, uint32_t value);
    void write16(uint32_t addr, uint16_t value);
    void write8(uint32_t addr, uint8_t value);

private:
    static uint32_t phys(uint32_t addr) { return addr & 0x1FFFFFFFu; }
    uint32_t io_read(uint32_t off) const;
    void io_write(uint32_t off, uint32_t value);
};

}  // namespace emups1
