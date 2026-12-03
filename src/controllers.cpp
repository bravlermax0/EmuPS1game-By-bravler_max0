#include "controllers.hpp"

#include "hardware.hpp"
#include "log.hpp"

#include <algorithm>
#include <cstring>

namespace emups1 {
namespace {

constexpr uint16_t kIrqCtrl = 1u << 7;

constexpr uint8_t kDigitalId = 0x41;
constexpr uint8_t kAnalogId = 0x73;

}  // namespace

void Controllers::reset() {
    buttons_ = 0xFFFF;
    for (uint8_t& a : axis_) {
        a = 0x80;
    }
    mode_ = 0x0D;
    ctrl_ = 0;
    baud_ = 0;
    rx_count_ = 0;
    rx_pos_ = 0;
    ack_ = false;
    pad_mode = 0;
}

void Controllers::set_button(int button, bool pressed) {
    if (button < 0 || button > 15) {
        return;
    }
    const uint16_t mask = 1u << button;
    if (pressed) {
        buttons_ &= ~mask;
    } else {
        buttons_ |= mask;
    }
    LOG_TRACE("PAD", "button %d %s", button, pressed ? "down" : "up");
}

void Controllers::set_axis(int axis, uint8_t value) {
    if (axis < 0 || axis > 3) {
        return;
    }
    axis_[axis] = value;
}

void Controllers::begin_transfer() {
    rx_count_ = 0;
    rx_pos_ = 0;
    if (pad_mode == 1) {
        rx_[rx_count_++] = kAnalogId;
    } else {
        rx_[rx_count_++] = kDigitalId;
    }
    rx_[rx_count_++] = static_cast<uint8_t>(buttons_ & 0xFFu);
    rx_[rx_count_++] = static_cast<uint8_t>(buttons_ >> 8);
    if (pad_mode == 1) {
        rx_[rx_count_++] = 0x00;  // mode: digital
        rx_[rx_count_++] = axis_[2];
        rx_[rx_count_++] = axis_[3];
        rx_[rx_count_++] = axis_[0];
        rx_[rx_count_++] = axis_[1];
    }
}

void Controllers::raise_irq() {
    if (hw != nullptr && (ctrl_ & 0x1000u) != 0) {
        hw->raise_irq(kIrqCtrl);
    }
}

uint8_t Controllers::read_data() {
    if (rx_pos_ < rx_count_) {
        const uint8_t value = rx_[rx_pos_++];
        ack_ = true;
        if (rx_pos_ >= rx_count_) {
            raise_irq();
        }
        return value;
    }
    return 0xFF;
}

void Controllers::write_data(uint8_t value) {
    if (value == 0x01) {
        LOG_TRACE("PAD", "access request");
        return;
    }
    if (value == 0x42) {
        begin_transfer();
        ack_ = true;
        raise_irq();
        return;
    }
    LOG_TRACE("PAD", "cmd %02X", value);
}

uint16_t Controllers::read_reg(uint32_t addr) {
    switch (addr & 0xFu) {
        case 0x0: return read_data();
        case 0x4: {
            uint16_t stat = 0x01;  // TX ready
            if (rx_pos_ < rx_count_) {
                stat |= 1u << 1;
            }
            if (ack_) {
                stat |= 1u << 7;
            }
            return stat;
        }
        case 0x8: return mode_;
        case 0xA: return ctrl_;
        case 0xE: return baud_;
        default: return 0;
    }
}

void Controllers::write_reg(uint32_t addr, uint16_t value) {
    switch (addr & 0xFu) {
        case 0x0: write_data(static_cast<uint8_t>(value)); break;
        case 0x8: mode_ = value & 0xFFFFu; break;
        case 0xA:
            ctrl_ = value & 0x3F2Fu;
            if ((ctrl_ & 0x40u) != 0) {
                ack_ = false;
            }
            if ((ctrl_ & 0x2000u) == 0) {
                rx_count_ = 0;
                rx_pos_ = 0;
            }
            LOG_TRACE("PAD", "ctrl=%04X", ctrl_);
            break;
        case 0xE: baud_ = value & 0xFFFFu; break;
        default: break;
    }
}

}  // namespace emups1
