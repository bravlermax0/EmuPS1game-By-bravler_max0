#pragma once

#include <cstddef>
#include <cstdint>

namespace emups1 {

// SPU: 24 hardware voices, 512 KB SPU RAM, 4-bit ADPCM decoding,
// simplified ADSR envelope, stereo 44100 Hz mixer.
// Registers occupy 0x1F801C00..0x1F801DFF, DMA channel 4.
class SPU {
public:
    static constexpr int kVoices = 24;
    static constexpr uint32_t kRamSize = 512 * 1024;

    uint8_t ram[kRamSize] = {};

    int16_t cd_audio_l = 0;  // CD-DA input, driven externally when available
    int16_t cd_audio_r = 0;

    void reset();

    uint16_t read16(uint32_t addr);
    void write16(uint32_t addr, uint16_t value);

    void dma_write_word(uint32_t word);
    uint32_t dma_read_word();

    void generate_samples(int16_t* out, size_t frames);

private:
    enum class EnvState { Off, Attack, Decay, Sustain, Release };

    struct Voice {
        uint16_t vol_l = 0;
        uint16_t vol_r = 0;
        uint16_t pitch = 0x1000;
        uint32_t start_addr = 0;
        uint32_t addr = 0;
        uint32_t repeat_addr = 0;
        uint16_t adsr1 = 0;
        uint16_t adsr2 = 0;
        EnvState env = EnvState::Off;
        int32_t env_vol = 0;
        int16_t hist1 = 0;
        int16_t hist2 = 0;
        int16_t samples[28] = {};
        uint32_t phase = 0;   // 12-bit fractional part
        int pos = 28;
        bool endx = false;
    };

    Voice voices_[kVoices];
    uint16_t main_vol_l_ = 0;
    uint16_t main_vol_r_ = 0;
    uint16_t reverb_vol_l_ = 0;
    uint16_t reverb_vol_r_ = 0;
    uint16_t cd_vol_l_ = 0;
    uint16_t cd_vol_r_ = 0;
    uint16_t ext_vol_l_ = 0;
    uint16_t ext_vol_r_ = 0;
    uint16_t ctrl_ = 0;
    uint16_t status_ = 0;
    uint32_t transfer_addr_ = 0;

    uint32_t key_on_pending_[3] = {};
    uint32_t key_off_pending_[3] = {};

    void key_on(int v);
    void key_off(int v);
    void decode_block(Voice& v);
    void advance_envelope(Voice& v);
    uint32_t addr_from_reg(uint16_t reg) const { return (static_cast<uint32_t>(reg) * 8u) & (kRamSize - 1u); }
};

}  // namespace emups1
