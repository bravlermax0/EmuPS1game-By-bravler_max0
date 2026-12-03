#include "controllers.hpp"

#include <cassert>
#include <cstdio>

using namespace emups1;

int main() {
    Controllers pads;
    pads.reset();

    // Digital pad protocol: 0x01 access, 0x42 read buttons -> id + 2 bytes
    pads.write_reg(0x1F80104A, 0x3002);  // select + TX enable + ACK IRQ? bit12=0
    pads.write_data(0x01);
    pads.write_data(0x42);

    assert((pads.read_reg(0x1F801044) & 0x02) != 0);  // RX not empty
    assert(pads.read_data() == 0x41);                 // digital pad id
    assert(pads.read_data() == 0xFF);                 // no buttons
    assert(pads.read_data() == 0xFF);

    // Press cross (bit 6 of second button byte)
    pads.set_button(Controllers::kCross, true);
    pads.write_data(0x01);
    pads.write_data(0x42);
    assert(pads.read_data() == 0x41);
    assert(pads.read_data() == 0xFF);
    assert(pads.read_data() == 0xBF);
    pads.set_button(Controllers::kCross, false);

    // Multiple buttons: start (bit3 byte1) + left (bit7 byte1)
    pads.set_button(Controllers::kStart, true);
    pads.set_button(Controllers::kLeft, true);
    pads.write_data(0x01);
    pads.write_data(0x42);
    assert(pads.read_data() == 0x41);
    assert(pads.read_data() == 0x77);
    assert(pads.read_data() == 0xFF);
    pads.set_button(Controllers::kStart, false);
    pads.set_button(Controllers::kLeft, false);

    // Deselect clears transfer
    pads.write_reg(0x1F80104A, 0x0000);
    assert(pads.read_data() == 0xFF);

    // Analog mode reports id 0x73 with 6 response bytes
    pads.pad_mode = 1;
    pads.write_reg(0x1F80104A, 0x3002);
    pads.write_data(0x01);
    pads.write_data(0x42);
    assert(pads.read_data() == 0x73);
    assert(pads.read_data() == 0xFF);
    assert(pads.read_data() == 0xFF);
    assert(pads.read_data() == 0x00);  // mode byte
    assert(pads.read_data() == 0x80);  // right stick X
    assert(pads.read_data() == 0x80);  // right stick Y
    assert(pads.read_data() == 0x80);  // left stick X
    assert(pads.read_data() == 0x80);  // left stick Y

    // Axis mapping
    pads.set_axis(0, 0xFF);
    pads.write_data(0x01);
    pads.write_data(0x42);
    pads.read_data();
    pads.read_data();
    pads.read_data();
    pads.read_data();
    assert(pads.read_data() == 0x80);  // right X unchanged
    assert(pads.read_data() == 0x80);
    assert(pads.read_data() == 0xFF);  // left X set

    // Unknown register reads return 0
    assert(pads.read_reg(0x1F801042) == 0);

    std::printf("pad_test: all tests passed\n");
    return 0;
}
