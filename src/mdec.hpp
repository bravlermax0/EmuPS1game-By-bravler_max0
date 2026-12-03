#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace emups1 {

// Macroblock decoder (MDEC): decompresses RLE-coded DCT macroblocks streamed
// over DMA channel 0 and outputs RGB bitmaps on DMA channel 1. Fed by CD-ROM
// FMV data (STR streams).
class MDEC {
public:
    void reset();

    // 0x1F801820: command/parameter write, decoded output read.
    void write_data(uint32_t value);
    uint32_t read_data();

    // 0x1F801824: status (read) / control (write).
    uint32_t read_status() const;
    void write_control(uint32_t value);

    // DMA ch0 (in) / ch1 (out).
    void dma_write_word(uint32_t value);
    uint32_t dma_read_word();
    bool dma_in_request() const;
    bool dma_out_request() const;

    bool decoding() const { return state_ == State::Decoding; }

private:
    enum class Command { None = 0, Decode = 1, SetQuant = 2, SetScale = 3 };
    enum class State { Idle, Decoding, SetQuantTable, SetScaleTable, NoCommand };

    void execute();
    bool decode_block(int block);
    void idct_block(const int16_t* blk, int16_t* out);
    void finish_macroblock();
    void push_output_word(uint32_t word);

    uint16_t pop_halfword();
    bool halfword_empty() const { return in_read_ == in_write_; }

    enum class Depth { Bit4 = 0, Bit8 = 1, Bit24 = 2, Bit15 = 3 };

    State state_ = State::Idle;
    Depth depth_ = Depth::Bit15;
    bool output_signed_ = false;
    bool stp_ = false;
    bool dma_in_enable_ = false;
    bool dma_out_enable_ = false;
    uint32_t remaining_halfwords_ = 0;

    std::array<uint16_t, 512> in_fifo_{};
    size_t in_read_ = 0;
    size_t in_write_ = 0;

    std::array<uint32_t, 192> out_fifo_{};
    size_t out_read_ = 0;
    size_t out_write_ = 0;

    std::array<uint8_t, 64> quant_luma_{};
    std::array<uint8_t, 64> quant_chroma_{};
    std::array<uint16_t, 64> scale_table_{};

    int current_block_ = 0;
    int current_coefficient_ = 64;
    uint16_t current_q_scale_ = 0;
    std::array<std::array<int16_t, 64>, 6> blocks_{};
    std::array<uint32_t, 256> block_rgb_{};
};

}  // namespace emups1
