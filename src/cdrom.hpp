#pragma once

#include <cstdint>
#include <deque>

#include "disc.hpp"

namespace emups1 {

class Hardware;

// CD-ROM controller: command/response protocol, sector streaming,
// enough of the real behavior for the BIOS to boot a disc image.
class CDROM {
public:
    Disc* disc = nullptr;
    Hardware* hw = nullptr;

    void reset();
    uint8_t read_reg(uint8_t reg);             // 0x1F801800 + (reg & 3)
    void write_reg(uint8_t reg, uint8_t value);
    void tick(uint32_t cycles);
    uint32_t dma_read_word32();                // DMA channel 3 (device -> RAM)

private:
    static constexpr uint32_t kCyclesPerSector = 7526;  // ~75 sectors per frame

    uint8_t index_ = 0;
    uint8_t mode_ = 0;
    uint8_t int_flags_ = 0;
    uint8_t int_enable_ = 0x1F;
    std::deque<uint8_t> params_;
    std::deque<uint8_t> response_;
    bool reading_ = false;
    bool data_ready_ = false;
    uint32_t data_pos_ = 0;
    uint32_t cur_lba_ = 0;
    uint32_t cycle_acc_ = 0;
    int pending_int_ = 0;
    uint8_t sector_[Disc::kRawSector] = {};

    void exec(uint8_t cmd);
    void respond(const uint8_t* bytes, int n, int int_num);
    void stat_response(int int_num);
    void set_int(int n);
    uint8_t make_stat() const;
    void start_read();
    void deliver_sector();
    static int param_count(uint8_t cmd);
};

}  // namespace emups1
