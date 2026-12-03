#include "hardware.hpp"

#include "gpu.hpp"
#include "memory.hpp"

#include <algorithm>

namespace emups1 {
namespace {

constexpr uint32_t kIrqVblank = 1u << 0;
constexpr uint32_t kIrqGpu = 1u << 1;
constexpr uint32_t kIrqDma = 1u << 3;
constexpr uint32_t kIrqTimer0 = 1u << 4;
constexpr uint32_t kIrqTimer1 = 1u << 5;
constexpr uint32_t kIrqTimer2 = 1u << 6;

}  // namespace

uint32_t Hardware::io_read32(uint32_t addr) {
    switch (addr) {
        case 0x1F801070u: return i_stat;
        case 0x1F801074u: return i_mask;
        case 0x1F8010F0u: return dpcr;
        case 0x1F8010F4u: return dicr;
        case 0x1F801810u: return gpu->read_gpuread();
        case 0x1F801814u: return gpu->read_status();
        default: break;
    }
    if (addr >= 0x1F801080u && addr < 0x1F8010F0u) {
        const int ch = (addr - 0x1F801080u) / 0x10;
        const int reg = ((addr - 0x1F801080u) % 0x10) / 4;
        switch (reg) {
            case 0: return channels[ch].madr;
            case 1: return channels[ch].bcr;
            case 2: return channels[ch].chcr;
            default: return 0;
        }
    }
    if (addr >= 0x1F801100u && addr < 0x1F801130u) {
        const int t = (addr - 0x1F801100u) / 0x10;
        const int reg = ((addr - 0x1F801100u) % 0x10) / 4;
        switch (reg) {
            case 0: return timers[t].value;
            case 1: return timers[t].ctrl;
            case 2: return timers[t].target;
            default: return 0;
        }
    }
    return 0;
}

uint16_t Hardware::io_read16(uint32_t addr) {
    return static_cast<uint16_t>(io_read32(addr & ~3u));
}

uint8_t Hardware::io_read8(uint32_t addr) {
    return static_cast<uint8_t>(io_read32(addr & ~3u));
}

void Hardware::io_write32(uint32_t addr, uint32_t value) {
    switch (addr) {
        case 0x1F801070u: i_stat &= value; return;
        case 0x1F801074u: i_mask = value & 0x7FFu; return;
        case 0x1F8010F0u: dpcr = value; return;
        case 0x1F8010F4u: dicr = value & 0x00FFFFFFu; return;
        case 0x1F801810u: gpu->write_gp0(value); return;
        case 0x1F801814u: gpu->write_gp1(value); return;
        default: break;
    }
    if (addr >= 0x1F801080u && addr < 0x1F8010F0u) {
        const int ch = (addr - 0x1F801080u) / 0x10;
        const int reg = ((addr - 0x1F801080u) % 0x10) / 4;
        switch (reg) {
            case 0: channels[ch].madr = value & 0xFFFFFFu; return;
            case 1: channels[ch].bcr = value; return;
            case 2: channels[ch].chcr = value;
                    if (value & (1u << 24)) {
                        run_channel(ch);
                    }
                    return;
            default: return;
        }
    }
    if (addr >= 0x1F801100u && addr < 0x1F801130u) {
        const int t = (addr - 0x1F801100u) / 0x10;
        const int reg = ((addr - 0x1F801100u) % 0x10) / 4;
        switch (reg) {
            case 0: timers[t].value = value & 0xFFFFu; return;
            case 1: timers[t].ctrl = value & 0x3FFu; return;
            case 2: timers[t].target = value & 0xFFFFu; return;
            default: return;
        }
    }
}

void Hardware::io_write16(uint32_t addr, uint16_t value) {
    io_write32(addr & ~3u, value);
}

void Hardware::io_write8(uint32_t addr, uint8_t value) {
    io_write32(addr & ~3u, value);
}

void Hardware::run_channel(int ch) {
    Channel& c = channels[ch];
    const uint32_t sync = (c.chcr >> 9) & 3u;
    const bool from_ram = (c.chcr & 1u) != 0;

    if (ch == 2) {
        if (sync == 2) {
            uint32_t addr = c.madr & 0x1FFFFCu;
            for (int guard = 0; guard < 100000; ++guard) {
                const uint32_t header = mem->read32(addr);
                const uint32_t count = header >> 24;
                for (uint32_t i = 0; i < count; ++i) {
                    const uint32_t word = mem->read32(addr + 4 + i * 4);
                    if (from_ram) {
                        gpu->write_gp0(word);
                    }
                }
                if (header & 0x800000u) {
                    break;
                }
                const uint32_t next = header & 0xFFFFFFu;
                if (next == 0xFFFFFFu || next < 4) {
                    break;
                }
                addr = next & ~3u;
            }
        } else {
            const uint32_t words = c.bcr & 0xFFFFu;
            uint32_t addr = c.madr & 0x1FFFFCu;
            for (uint32_t i = 0; i < words; ++i) {
                if (from_ram) {
                    gpu->write_gp0(mem->read32(addr));
                } else {
                    mem->write32(addr, gpu->read_gpuread());
                }
                addr = (addr + 4) & 0x1FFFFCu;
            }
        }
    } else if (ch == 6) {
        const uint32_t count = c.bcr & 0xFFFFu;
        uint32_t addr = c.madr & 0x1FFFFCu;
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t next = (i == count - 1) ? 0xFFFFFFu : (addr - 4) & 0x1FFFFCu;
            mem->write32(addr, next);
            addr = (addr - 4) & 0x1FFFFCu;
        }
    } else {
        const uint32_t words = c.bcr & 0xFFFFu;
        uint32_t addr = c.madr & 0x1FFFFCu;
        for (uint32_t i = 0; i < words; ++i) {
            if (from_ram) {
                mem->write32(addr, 0);
            } else {
                mem->write32(addr, mem->read32(addr));
            }
            addr = (addr + 4) & 0x1FFFFCu;
        }
    }

    c.chcr &= ~(1u << 24);
    dicr |= 1u << (8 + ch);
    if ((dicr & (1u << (24 + ch))) && (dicr & (1u << 23))) {
        raise_irq(kIrqDma);
    }
}

void Hardware::process_dma() {
    for (int ch = 0; ch < 7; ++ch) {
        const bool enable = ((dpcr >> (ch * 4 + 3)) & 1u) != 0;
        if (enable && (channels[ch].chcr & (1u << 24))) {
            run_channel(ch);
        }
    }
}

void Hardware::tick(uint32_t cycles) {
    static const uint32_t kIrqBits[3] = {kIrqTimer0, kIrqTimer1, kIrqTimer2};
    const uint32_t inc[3] = {cycles / 6 + 1, cycles / 2213 + 1, cycles};
    for (int t = 0; t < 3; ++t) {
        Timer& tm = timers[t];
        if (tm.target == 0) {
            continue;
        }
        tm.value += inc[t];
        if (tm.value >= tm.target) {
            tm.value %= tm.target;
            raise_irq(kIrqBits[t]);
        }
    }
}

void Hardware::end_frame() {
    raise_irq(kIrqVblank);
    if (gpu->irq) {
        raise_irq(kIrqGpu);
    }
}

}  // namespace emups1
