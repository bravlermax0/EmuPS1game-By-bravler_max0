#include "mdec.hpp"

#include "log.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace emups1 {
namespace {

// Zigzag: encoded coefficient position -> natural (row-major) position.
constexpr int kZigzag[64] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

int16_t sign_extend_10(uint32_t v) {
    return static_cast<int16_t>(static_cast<int32_t>(v << 22) >> 22);
}


int32_t clamp9(int32_t v) {
    return std::clamp<int32_t>(v, -128, 127);
}

}  // namespace

void MDEC::reset() {
    state_ = State::Idle;
    depth_ = Depth::Bit15;
    output_signed_ = false;
    stp_ = false;
    dma_in_enable_ = false;
    dma_out_enable_ = false;
    remaining_halfwords_ = 0;
    in_read_ = 0;
    in_write_ = 0;
    out_read_ = 0;
    out_write_ = 0;
    quant_luma_.fill(0);
    quant_chroma_.fill(0);
    scale_table_.fill(0);
    current_block_ = 0;
    current_coefficient_ = 64;
    current_q_scale_ = 0;
}

uint32_t MDEC::read_status() const {
    uint32_t status = 0;
    if (out_read_ == out_write_) status |= 1u << 31;
    if (static_cast<size_t>(in_write_ - in_read_) >= in_fifo_.size()) status |= 1u << 30;
    if (state_ != State::Idle) status |= 1u << 29;
    if (dma_in_request()) status |= 1u << 28;
    if (dma_out_request()) status |= 1u << 27;
    status |= (static_cast<uint32_t>(depth_) & 3u) << 25;
    if (output_signed_) status |= 1u << 24;
    if (stp_) status |= 1u << 23;
    status |= (static_cast<uint32_t>(current_block_) & 7u) << 16;
    status |= (remaining_halfwords_ / 2) & 0xFFFFu;
    return status;
}

void MDEC::write_control(uint32_t value) {
    if (value & (1u << 31)) {
        LOG_DEBUG("MDEC", "soft reset");
        const bool in = dma_in_enable_;
        const bool out = dma_out_enable_;
        reset();
        dma_in_enable_ = in;
        dma_out_enable_ = out;
        return;
    }
    dma_in_enable_ = (value & (1u << 30)) != 0;
    dma_out_enable_ = (value & (1u << 29)) != 0;
    LOG_DEBUG("MDEC", "control: dma_in=%d dma_out=%d", dma_in_enable_, dma_out_enable_);
    execute();
}

void MDEC::write_data(uint32_t value) {
    if (in_write_ - in_read_ >= in_fifo_.size()) {
        LOG_WARN("MDEC", "write to full data-in fifo: %08X", value);
        return;
    }
    in_fifo_[in_write_++ % in_fifo_.size()] = static_cast<uint16_t>(value & 0xFFFFu);
    in_fifo_[in_write_++ % in_fifo_.size()] = static_cast<uint16_t>(value >> 16);
    execute();
}

uint16_t MDEC::pop_halfword() {
    return in_fifo_[in_read_++ % in_fifo_.size()];
}

uint32_t MDEC::read_data() {
    if (out_read_ == out_write_) {
        LOG_WARN("MDEC", "read from empty data-out fifo");
        return 0xFFFFFFFFu;
    }
    const uint32_t value = out_fifo_[out_read_++ % out_fifo_.size()];
    execute();
    return value;
}

void MDEC::push_output_word(uint32_t word) {
    if (out_write_ - out_read_ >= out_fifo_.size()) {
        LOG_WARN("MDEC", "data-out fifo overflow");
        return;
    }
    out_fifo_[out_write_++ % out_fifo_.size()] = word;
}

bool MDEC::dma_in_request() const {
    return dma_in_enable_ && state_ != State::Idle &&
           static_cast<size_t>(in_write_ - in_read_) + 2 <= in_fifo_.size();
}

bool MDEC::dma_out_request() const {
    return dma_out_enable_ && out_read_ != out_write_;
}

void MDEC::dma_write_word(uint32_t value) {
    write_data(value);
}

uint32_t MDEC::dma_read_word() {
    return read_data();
}

void MDEC::execute() {
    for (;;) {
        switch (state_) {
            case State::Idle: {
                if (in_write_ - in_read_ < 2) return;

                const uint16_t lo = pop_halfword();
                const uint16_t hi = pop_halfword();
                const uint32_t cw = static_cast<uint32_t>(lo) | (static_cast<uint32_t>(hi) << 16);
                stp_ = (cw & (1u << 25)) != 0;
                output_signed_ = (cw & (1u << 26)) != 0;
                depth_ = static_cast<Depth>((cw >> 27) & 3u);

                const uint32_t cmd = (cw >> 29) & 7u;
                uint32_t words = cw & 0xFFFFu;
                switch (cmd) {
                    case 1:
                        state_ = State::Decoding;
                        break;
                    case 2:
                        words = 16 + ((cw & 1) != 0 ? 16 : 0);
                        state_ = State::SetQuantTable;
                        break;
                    case 3:
                        words = 32;
                        state_ = State::SetScaleTable;
                        break;
                    default:
                        state_ = State::NoCommand;
                        break;
                }
                remaining_halfwords_ = words * 2;
                LOG_DEBUG("MDEC", "command %u, %u parameter words", cmd, words);
                continue;
            }

            case State::SetQuantTable: {
                if (in_write_ - in_read_ < remaining_halfwords_) return;
                const bool color = remaining_halfwords_ > 32;
                auto upload = [&](std::array<uint8_t, 64>& table) {
                    for (int i = 0; i < 32; ++i) {
                        const uint16_t h = pop_halfword();
                        table[i * 2] = static_cast<uint8_t>(h & 0xFFu);
                        table[i * 2 + 1] = static_cast<uint8_t>(h >> 8);
                    }
                    remaining_halfwords_ -= 32;
                };
                upload(quant_luma_);
                if (color) upload(quant_chroma_);
                if (remaining_halfwords_ == 0) state_ = State::Idle;
                LOG_DEBUG("MDEC", "quant table uploaded (color=%d)", color);
                continue;
            }

            case State::SetScaleTable: {
                if (in_write_ - in_read_ < remaining_halfwords_) return;
                std::array<uint16_t, 64> values{};
                for (int i = 0; i < 64; ++i) values[i] = pop_halfword();
                remaining_halfwords_ -= 64;
                if (remaining_halfwords_ == 0) state_ = State::Idle;
                LOG_DEBUG("MDEC", "idct scale table uploaded (exact IDCT used)");
                continue;
            }

            case State::NoCommand:
                while (remaining_halfwords_ > 0 && !halfword_empty()) {
                    pop_halfword();
                    --remaining_halfwords_;
                }
                if (remaining_halfwords_ > 0) return;
                state_ = State::Idle;
                continue;

            case State::Decoding: {
                if (out_read_ != out_write_) return;

                while (current_block_ < 6) {
                    if (halfword_empty() || remaining_halfwords_ == 0) return;
                    if (!decode_block(current_block_)) return;
                    ++current_block_;
                }

                if (out_read_ != out_write_) return;
                finish_macroblock();
                current_block_ = 0;
                current_coefficient_ = 64;
                if (remaining_halfwords_ == 0) state_ = State::Idle;
                continue;
            }
        }
    }
}

bool MDEC::decode_block(int block) {
    auto& blk = blocks_[block];
    blk.fill(0);

    uint16_t n = 0;
    for (;;) {
        if (halfword_empty() || remaining_halfwords_ == 0) return false;
        n = pop_halfword();
        --remaining_halfwords_;
        if (n != 0xFE00u) break;
    }

    const uint8_t* qt = (block < 2) ? quant_chroma_.data() : quant_luma_.data();
    current_q_scale_ = static_cast<uint16_t>((n >> 10) & 0x3Fu);
    current_coefficient_ = 0;

    int32_t val = sign_extend_10(n & 0x3FFu);
    int32_t coeff = (current_q_scale_ == 0) ? val * 2 : val * qt[0];
    coeff = std::clamp(coeff, -0x400, 0x3FF);
    if (current_q_scale_ == 0) blk[0] = static_cast<int16_t>(coeff);
    else blk[kZigzag[0]] = static_cast<int16_t>(coeff);

    while (current_coefficient_ < 63) {
        if (halfword_empty() || remaining_halfwords_ == 0) return false;
        n = pop_halfword();
        --remaining_halfwords_;
        if (n == 0xFE00u) break;

        current_coefficient_ += static_cast<int>((n >> 10) & 0x3Fu) + 1;
        if (current_coefficient_ > 63) break;

        val = sign_extend_10(n & 0x3FFu);
        if (current_q_scale_ == 0) {
            coeff = val * 2;
            blk[current_coefficient_] = static_cast<int16_t>(std::clamp(coeff, -0x400, 0x3FF));
        } else {
            coeff = (val * qt[current_coefficient_] * current_q_scale_ + 4) / 8;
            coeff = std::clamp(coeff, -0x400, 0x3FF);
            blk[kZigzag[current_coefficient_]] = static_cast<int16_t>(coeff);
        }
    }
    current_coefficient_ = 64;

    std::array<int16_t, 64> out{};
    idct_block(blk.data(), out.data());
    blk = out;
    return true;
}

void MDEC::idct_block(const int16_t* blk, int16_t* out) {
    double tmp[64];

    for (int x = 0; x < 8; ++x) {
        const bool all_zero = (blk[x + 8] | blk[x + 16] | blk[x + 24] |
                               blk[x + 32] | blk[x + 40] | blk[x + 48] | blk[x + 56]) == 0;
        if (all_zero) {
            const double dc = blk[x] * 0.3535533905932738;
            for (int y = 0; y < 8; ++y) tmp[y * 8 + x] = dc;
            continue;
        }
        for (int y = 0; y < 8; ++y) {
            double sum = 0.0;
            for (int u = 0; u < 8; ++u) {
                const double a = (u == 0) ? (1.0 / std::sqrt(2.0)) : 1.0;
                sum += a * blk[u * 8 + x] * std::cos((2 * y + 1) * u * 3.14159265358979 / 16.0);
            }
            tmp[y * 8 + x] = sum / 2.0;
        }
    }

    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            double sum = 0.0;
            for (int v = 0; v < 8; ++v) {
                const double a = (v == 0) ? (1.0 / std::sqrt(2.0)) : 1.0;
                sum += a * tmp[y * 8 + v] * std::cos((2 * x + 1) * v * 3.14159265358979 / 16.0);
            }
            const double f = sum / 2.0;
            out[y * 8 + x] = static_cast<int16_t>(clamp9(static_cast<int32_t>(std::lround(f))));
        }
    }
}

void MDEC::finish_macroblock() {
    auto pixel = [&](int x, int y) -> uint32_t {
        const int16_t cr = blocks_[0][(y / 2) * 8 + x / 2];
        const int16_t cb = blocks_[1][(y / 2) * 8 + x / 2];
        const int16_t& yblk = blocks_[2 + (y / 8) * 2 + x / 8][(y % 8) * 8 + x % 8];

        const int32_t r = clamp9(yblk + ((359 * cr + 0x80) >> 8));
        const int32_t g = clamp9(yblk + ((((-88 * cb) & ~0x1F) + ((-183 * cr) & ~0x07) + 0x80) >> 8));
        const int32_t b = clamp9(yblk + ((454 * cb + 0x80) >> 8));
        const int32_t add = output_signed_ ? 0 : 0x80;
        return static_cast<uint32_t>((r + add) & 0xFFu) |
               (static_cast<uint32_t>((g + add) & 0xFFu) << 8) |
               (static_cast<uint32_t>((b + add) & 0xFFu) << 16);
    };

    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x)
            block_rgb_[y * 16 + x] = pixel(x, y);

    switch (depth_) {
        case Depth::Bit24: {
            uint8_t bytes[768];
            for (int i = 0; i < 256; ++i) {
                bytes[i * 3 + 0] = static_cast<uint8_t>(block_rgb_[i] & 0xFFu);
                bytes[i * 3 + 1] = static_cast<uint8_t>((block_rgb_[i] >> 8) & 0xFFu);
                bytes[i * 3 + 2] = static_cast<uint8_t>((block_rgb_[i] >> 16) & 0xFFu);
            }
            for (int i = 0; i < 192; ++i) {
                push_output_word(static_cast<uint32_t>(bytes[i * 4]) |
                                 (static_cast<uint32_t>(bytes[i * 4 + 1]) << 8) |
                                 (static_cast<uint32_t>(bytes[i * 4 + 2]) << 16) |
                                 (static_cast<uint32_t>(bytes[i * 4 + 3]) << 24));
            }
            break;
        }
        case Depth::Bit15: {
            const uint32_t a = stp_ ? 0x8000u : 0u;
            for (int i = 0; i < 256; i += 2) {
                auto to15 = [&](uint32_t rgb) {
                    const uint32_t r = std::min(((rgb & 0xFFu) + 4) >> 3, 0x1Fu);
                    const uint32_t g = std::min((((rgb >> 8) & 0xFFu) + 4) >> 3, 0x1Fu);
                    const uint32_t b = std::min((((rgb >> 16) & 0xFFu) + 4) >> 3, 0x1Fu);
                    return r | (g << 5) | (b << 10) | a;
                };
                push_output_word(to15(block_rgb_[i]) | (to15(block_rgb_[i + 1]) << 16));
            }
            break;
        }
        case Depth::Bit8:
            for (int i = 0; i < 256; i += 4) {
                push_output_word((block_rgb_[i] & 0xFFu) |
                                 ((block_rgb_[i + 1] & 0xFFu) << 8) |
                                 ((block_rgb_[i + 2] & 0xFFu) << 16) |
                                 ((block_rgb_[i + 3] & 0xFFu) << 24));
            }
            break;
        case Depth::Bit4:
            for (int i = 0; i < 256; i += 8) {
                uint32_t value = 0;
                for (int j = 0; j < 8; ++j)
                    value |= ((block_rgb_[i + j] & 0xFFu) >> 4) << (j * 4);
                push_output_word(value);
            }
            break;
    }

    LOG_TRACE("MDEC", "macroblock decoded (%d bpp output)",
              depth_ == Depth::Bit24 ? 24 : (depth_ == Depth::Bit15 ? 15 :
              (depth_ == Depth::Bit8 ? 8 : 4)));
}

}  // namespace emups1
