#pragma once

#include <cstdint>

#include "log.hpp"

namespace emups1 {

class GPU;
class Memory;
class CDROM;
class MDEC;
class SPU;
class Controllers;

// Interrupt controller, DMA controller and root counters (timers).
class Hardware {
public:
    GPU* gpu = nullptr;
    Memory* mem = nullptr;
    CDROM* cdrom = nullptr;
    MDEC* mdec = nullptr;
    SPU* spu = nullptr;
    Controllers* pads = nullptr;

    uint32_t i_stat = 0;
    uint32_t i_mask = 0;

    // DMA channels: 0 MDECin, 1 MDECout, 2 GPU, 3 CDROM, 4 SPU, 5 PIO, 6 OTC
    struct Channel {
        uint32_t madr = 0;
        uint32_t bcr = 0;
        uint32_t chcr = 0;
    } channels[7];
    uint32_t dpcr = 0x07654321u;
    uint32_t dicr = 0;

    struct Timer {
        uint32_t value = 0;
        uint32_t target = 0;
        uint32_t ctrl = 0;
    } timers[3];

    void raise_irq(uint32_t bit) {
        if ((i_stat & bit) == 0) {
            LOG_TRACE("IRQ", "raise %02X", bit);
        }
        i_stat |= bit;
    }
    void ack_irq(uint32_t bits) { i_stat &= ~bits; }

    uint32_t io_read32(uint32_t addr);
    uint16_t io_read16(uint32_t addr);
    uint8_t io_read8(uint32_t addr);
    void io_write32(uint32_t addr, uint32_t value);
    void io_write16(uint32_t addr, uint16_t value);
    void io_write8(uint32_t addr, uint8_t value);

    void tick(uint32_t cycles);
    void process_dma();
    void end_frame();

private:
    void run_channel(int ch);
};

}  // namespace emups1
