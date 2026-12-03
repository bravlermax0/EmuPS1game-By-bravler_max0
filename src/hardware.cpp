#include "hardware.hpp"

#include "cdrom.hpp"
#include "controllers.hpp"
#include "gpu.hpp"
#include "log.hpp"
#include "mdec.hpp"
#include "memory.hpp"
#include "spu.hpp"

#include <algorithm>

namespace emups1 {
namespace {

constexpr uint32_t kIrqVblank = 1u << 0;
constexpr uint32_t kIrqGpu = 1u << 1;
constexpr uint32_t kIrqCdrom = 1u << 2;
constexpr uint32_t kIrqDma = 1u << 3;
constexpr uint32_t kIrqTimer0 = 1u << 4;
constexpr uint32_t kIrqTimer1 = 1u << 5;
constexpr uint32_t kIrqTimer2 = 1u << 6;
constexpr uint32_t kIrqCtrl = 1u << 7;

bool is_joy_reg(uint32_t addr) {
    return addr >= 0x1F801040u && addr <= 0x1F80104Fu;
}

bool is_spu_reg(uint32_t addr) {
    return addr >= 0x1F801C00u && addr <= 0x1F801DFFu;
}

bool is_cdrom_reg(uint32_t addr) {
    return addr >= 0x1F801800u && addr <= 0x1F801803u;
}

}  // namespace

uint32_t Hardware::io_read32(uint32_t addr) {
    if (is_joy_reg(addr) && pads != nullptr) {
        return pads->read_reg(addr & ~1u);
    }
    if (is_spu_reg(addr) && spu != nullptr) {
        return spu->read16(addr & ~1u);
    }
    if (is_cdrom_reg(addr) && cdrom != nullptr) {
        return cdrom->read_reg(static_cast<uint8_t>(addr & 3u));
    }
    switch (addr) {
        case 0x1F801070u: return i_stat;
        case 0x1F801074u: return i_mask;
        case 0x1F8010F0u: return dpcr;
        case 0x1F8010F4u: return dicr;
        case 0x1F801810u: return gpu->read_gpuread();
        case 0x1F801814u: return gpu->read_status();
        case 0x1F801820u: return mdec != nullptr ? mdec->read_data() : 0xFFFFFFFFu;
        case 0x1F801824u: return mdec != nullptr ? mdec->read_status() : 0;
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
    if (is_joy_reg(addr) && pads != nullptr) {
        return pads->read_reg(addr);
    }
    if (is_spu_reg(addr) && spu != nullptr) {
        return spu->read16(addr);
    }
    if (is_cdrom_reg(addr) && cdrom != nullptr) {
        return cdrom->read_reg(static_cast<uint8_t>(addr & 3u));
    }
    return static_cast<uint16_t>(io_read32(addr & ~3u));
}

uint8_t Hardware::io_read8(uint32_t addr) {
    if (is_joy_reg(addr) && pads != nullptr) {
        return static_cast<uint8_t>(pads->read_reg(addr & ~1u));
    }
    if (is_spu_reg(addr) && spu != nullptr) {
        return static_cast<uint8_t>(spu->read16(addr & ~1u));
    }
    if (is_cdrom_reg(addr) && cdrom != nullptr) {
        return cdrom->read_reg(static_cast<uint8_t>(addr & 3u));
    }
    return static_cast<uint8_t>(io_read32(addr & ~3u));
}

void Hardware::io_write32(uint32_t addr, uint32_t value) {
    if (is_joy_reg(addr) && pads != nullptr) {
        pads->write_reg(addr & ~1u, static_cast<uint16_t>(value));
        return;
    }
    if (is_spu_reg(addr) && spu != nullptr) {
        spu->write16(addr & ~1u, static_cast<uint16_t>(value));
        return;
    }
    if (is_cdrom_reg(addr) && cdrom != nullptr) {
        cdrom->write_reg(static_cast<uint8_t>(addr & 3u), static_cast<uint8_t>(value));
        return;
    }
    switch (addr) {
        case 0x1F801070u: i_stat &= value; return;
        case 0x1F801074u: i_mask = value & 0x7FFu; return;
        case 0x1F8010F0u: dpcr = value; return;
        case 0x1F8010F4u: dicr = value & 0x00FFFFFFu; return;
        case 0x1F801810u: gpu->write_gp0(value); return;
        case 0x1F801814u: gpu->write_gp1(value); return;
        case 0x1F801820u: if (mdec != nullptr) mdec->write_data(value); return;
        case 0x1F801824u: if (mdec != nullptr) mdec->write_control(value); return;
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
    if (is_joy_reg(addr) && pads != nullptr) {
        pads->write_reg(addr, value);
        return;
    }
    if (is_spu_reg(addr) && spu != nullptr) {
        spu->write16(addr, value);
        return;
    }
    if (is_cdrom_reg(addr) && cdrom != nullptr) {
        cdrom->write_reg(static_cast<uint8_t>(addr & 3u), static_cast<uint8_t>(value));
        return;
    }
    io_write32(addr & ~3u, value);
}

void Hardware::io_write8(uint32_t addr, uint8_t value) {
    if (is_joy_reg(addr) && pads != nullptr) {
        pads->write_reg(addr & ~1u, value);
        return;
    }
    if (is_spu_reg(addr) && spu != nullptr) {
        spu->write16(addr & ~1u, value);
        return;
    }
    if (is_cdrom_reg(addr) && cdrom != nullptr) {
        cdrom->write_reg(static_cast<uint8_t>(addr & 3u), value);
        return;
    }
    io_write32(addr & ~3u, value);
}

void Hardware::run_channel(int ch) {
    Channel& c = channels[ch];
    const uint32_t sync = (c.chcr >> 9) & 3u;
    const bool from_ram = (c.chcr & 1u) != 0;
    LOG_DEBUG("DMA", "ch%d run: madr=%06X bcr=%08X chcr=%08X", ch, c.madr, c.bcr, c.chcr);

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
    } else if (ch == 0 || ch == 1) {
        if (mdec == nullptr) {
            return;
        }
        const uint32_t words = c.bcr & 0xFFFFu;
        uint32_t addr = c.madr & 0x1FFFFCu;
        for (uint32_t i = 0; i < words; ++i) {
            if (from_ram) {
                mdec->dma_write_word(mem->read32(addr));
            } else {
                mem->write32(addr, mdec->dma_read_word());
            }
            addr = (addr + 4) & 0x1FFFFCu;
        }
    } else if (ch == 4) {
        if (spu == nullptr) {
            return;
        }
        const uint32_t words = c.bcr & 0xFFFFu;
        uint32_t addr = c.madr & 0x1FFFFCu;
        for (uint32_t i = 0; i < words; ++i) {
            if (from_ram) {
                spu->dma_write_word(mem->read32(addr));
            } else {
                mem->write32(addr, spu->dma_read_word());
            }
            addr = (addr + 4) & 0x1FFFFCu;
        }
    } else if (ch == 3) {
        const uint32_t words = c.bcr & 0xFFFFu;
        uint32_t addr = c.madr & 0x1FFFFCu;
        for (uint32_t i = 0; i < words; ++i) {
            if (!from_ram && cdrom != nullptr) {
                mem->write32(addr, cdrom->dma_read_word32());
            }
            addr = (addr + 4) & 0x1FFFFCu;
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
    LOG_TRACE("DMA", "ch%d done", ch);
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
    if (cdrom != nullptr) {
        cdrom->tick(cycles);
    }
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
