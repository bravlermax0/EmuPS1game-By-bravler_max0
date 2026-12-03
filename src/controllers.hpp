#pragma once

#include <cstdint>

namespace emups1 {

class Hardware;

// JOY serial port: digital pad (id 0x41) or DualShock analog (id 0x73),
// memory card port stub. Registers 0x1F801040..0x1F80104E.
class Controllers {
public:
    enum PadButton {
        kSelect = 0, kL3, kR3, kStart,
        kUp, kRight, kDown, kLeft,
        kL2, kR2, kL1, kR1,
        kTriangle, kCircle, kCross, kSquare,
    };

    Hardware* hw = nullptr;
    int pad_mode = 0;  // 0 = digital, 1 = analog (DualShock)

    void reset();

    void set_button(int button, bool pressed);
    void set_axis(int axis, uint8_t value);  // 0 LX, 1 LY, 2 RX, 3 RY

    uint8_t read_data();
    void write_data(uint8_t value);

    uint16_t read_reg(uint32_t addr);
    void write_reg(uint32_t addr, uint16_t value);

private:
    uint16_t buttons_ = 0xFFFF;  // active-low pressed mask
    uint8_t axis_[4] = {0x80, 0x80, 0x80, 0x80};
    uint16_t mode_ = 0;
    uint16_t ctrl_ = 0;
    uint16_t baud_ = 0;

    uint8_t rx_[16] = {};
    int rx_count_ = 0;
    int rx_pos_ = 0;
    bool ack_ = false;

    void begin_transfer();
    void raise_irq();
};

}  // namespace emups1
