#include "memory.hpp"

#include <cstdio>
#include <cstring>

namespace emups1 {

bool Memory::load_bios_file(const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return false;
    }
    std::memset(bios, 0, sizeof(bios));
    const size_t read = std::fread(bios, 1, sizeof(bios), file);
    std::fclose(file);
    return read == sizeof(bios);
}

uint8_t* Memory::resolve(uint32_t p) {
    if (p < kRamSize) {
        return &ram[p];
    }
    if (p >= 0x1F800000u && p < 0x1F800000u + kScratchpadSize) {
        return &scratchpad[p - 0x1F800000u];
    }
    if (p >= 0x1FC00000u && p < 0x1FC00000u + kBiosSize) {
        return &bios[p - 0x1FC00000u];
    }
    return nullptr;
}

uint32_t Memory::io_read(uint32_t off) const {
    if (off == 0x814u) {
        return 0x1C000000u;
    }
    uint32_t value = 0;
    if (off + 4 <= kIoSize) {
        std::memcpy(&value, &io[off], sizeof(value));
    }
    return value;
}

void Memory::io_write(uint32_t off, uint32_t value) {
    if (off + 4 <= kIoSize) {
        std::memcpy(&io[off], &value, sizeof(value));
    }
}

uint32_t Memory::read32(uint32_t addr) {
    const uint32_t p = phys(addr) & ~3u;
    if (p < kRamSize) {
        uint32_t value;
        std::memcpy(&value, &ram[p], 4);
        return value;
    }
    if (p >= kIoBase && p < kIoBase + kIoSize) {
        return io_read(p - kIoBase);
    }
    const uint8_t* ptr = resolve(p);
    if (ptr != nullptr) {
        uint32_t value;
        std::memcpy(&value, ptr, 4);
        return value;
    }
    return 0;
}

uint16_t Memory::read16(uint32_t addr) {
    const uint32_t p = phys(addr) & ~1u;
    if (p >= kIoBase && p < kIoBase + kIoSize) {
        return static_cast<uint16_t>(io_read(p - kIoBase));
    }
    const uint8_t* ptr = resolve(p);
    if (ptr == nullptr) {
        return 0;
    }
    uint16_t value;
    std::memcpy(&value, ptr, 2);
    return value;
}

uint8_t Memory::read8(uint32_t addr) {
    const uint32_t p = phys(addr);
    if (p >= kIoBase && p < kIoBase + kIoSize) {
        return static_cast<uint8_t>(io_read(p - kIoBase));
    }
    const uint8_t* ptr = resolve(p);
    if (ptr == nullptr) {
        return 0;
    }
    return *ptr;
}

void Memory::write32(uint32_t addr, uint32_t value) {
    const uint32_t p = phys(addr) & ~3u;
    if (p < kRamSize) {
        std::memcpy(&ram[p], &value, 4);
        return;
    }
    if (p >= kIoBase && p < kIoBase + kIoSize) {
        io_write(p - kIoBase, value);
        return;
    }
    uint8_t* ptr = resolve(p);
    if (ptr != nullptr) {
        std::memcpy(ptr, &value, 4);
    }
}

void Memory::write16(uint32_t addr, uint16_t value) {
    const uint32_t p = phys(addr) & ~1u;
    if (p >= kIoBase && p < kIoBase + kIoSize) {
        io_write(p - kIoBase, value);
        return;
    }
    uint8_t* ptr = resolve(p);
    if (ptr != nullptr) {
        std::memcpy(ptr, &value, 2);
    }
}

void Memory::write8(uint32_t addr, uint8_t value) {
    const uint32_t p = phys(addr);
    if (p >= kIoBase && p < kIoBase + kIoSize) {
        io_write(p - kIoBase, value);
        return;
    }
    uint8_t* ptr = resolve(p);
    if (ptr != nullptr) {
        *ptr = value;
    }
}

}  // namespace emups1
