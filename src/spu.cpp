#include "spu.hpp"

#include "log.hpp"

#include <algorithm>
#include <cstring>

namespace emups1 {
namespace {

constexpr int32_t kAdpcmFilter[5][2] = {
    {0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60},
};

int16_t clamp16(int32_t v) {
    if (v < -32768) return -32768;
    if (v > 32767) return 32767;
    return static_cast<int16_t>(v);
}

int32_t apply_filter(int32_t s0, int f, int16_t h1, int16_t h2) {
    if (f >= 5) f = 4;
    const int32_t out = s0 + ((h1 * kAdpcmFilter[f][0] + h2 * kAdpcmFilter[f][1]) >> 6);
    return clamp16(out);
}

uint32_t wrap_ram(uint32_t addr) { return addr & (SPU::kRamSize - 1u); }

}  // namespace

void SPU::reset() {
    std::memset(ram, 0, sizeof(ram));
    for (Voice& v : voices_) {
        v = Voice{};
    }
    main_vol_l_ = main_vol_r_ = 0;
    reverb_vol_l_ = reverb_vol_r_ = 0;
    cd_vol_l_ = cd_vol_r_ = 0;
    ext_vol_l_ = ext_vol_r_ = 0;
    ctrl_ = 0;
    status_ = 0;
    transfer_addr_ = 0;
    std::memset(key_on_pending_, 0, sizeof(key_on_pending_));
    std::memset(key_off_pending_, 0, sizeof(key_off_pending_));
    cd_audio_l = cd_audio_r = 0;
}

void SPU::key_on(int v) {
    Voice& vc = voices_[v];
    vc.addr = addr_from_reg(static_cast<uint16_t>(vc.start_addr));
    vc.repeat_addr = vc.addr;
    vc.hist1 = vc.hist2 = 0;
    vc.phase = 0;
    vc.pos = 28;
    vc.endx = false;
    vc.env = EnvState::Attack;
    if (vc.env_vol == 0) {
        vc.env_vol = 0;
    }
    decode_block(vc);
    LOG_TRACE("SPU", "key on voice %d addr=%04X", v, vc.addr);
}

void SPU::key_off(int v) {
    Voice& vc = voices_[v];
    if (vc.env != EnvState::Off) {
        vc.env = EnvState::Release;
    }
    LOG_TRACE("SPU", "key off voice %d", v);
}

void SPU::decode_block(Voice& v) {
    const uint32_t base = wrap_ram(v.addr);
    const uint8_t header1 = ram[base];
    const uint8_t header2 = ram[base + 1];
    const int shift = header2 & 0xF;
    const int filter = (header2 >> 4) & 0x7;
    const uint8_t flags = header1;

    for (int b = 0; b < 14; ++b) {
        const uint8_t byte = ram[base + 2 + b];
        const int nib_lo = byte & 0xF;
        const int nib_hi = byte >> 4;
        const int32_t raw_lo = ((nib_lo < 8 ? nib_lo : nib_lo - 16) << 12) >> shift;
        const int32_t s_lo = apply_filter(raw_lo, filter, v.hist1, v.hist2);
        v.hist2 = v.hist1;
        v.hist1 = s_lo;
        v.samples[b * 2] = s_lo;
        const int32_t raw_hi = ((nib_hi < 8 ? nib_hi : nib_hi - 16) << 12) >> shift;
        const int32_t s_hi = apply_filter(raw_hi, filter, v.hist1, v.hist2);
        v.hist2 = v.hist1;
        v.hist1 = s_hi;
        v.samples[b * 2 + 1] = s_hi;
    }

    if (flags & 0x04) {
        v.repeat_addr = v.addr;
    }
    if (flags & 0x01) {
        v.endx = true;
        if (flags & 0x02) {
            v.addr = v.repeat_addr;
        } else {
            v.env = EnvState::Release;
        }
    } else {
        v.addr = wrap_ram(v.addr + 16);
    }
}

void SPU::advance_envelope(Voice& v) {
    switch (v.env) {
        case EnvState::Off:
            v.env_vol = 0;
            return;
        case EnvState::Attack: {
            const int rate = v.adsr1 & 0x7F;
            const int step = (rate == 0x7F) ? 0x4000 : (32 + rate * 16);
            v.env_vol += step;
            if (v.env_vol >= 0x7FFF) {
                v.env_vol = 0x7FFF;
                v.env = EnvState::Decay;
            }
            break;
        }
        case EnvState::Decay: {
            const int rate = (v.adsr1 >> 8) & 0xF;
            const int step = 16 << rate;
            const int level = (v.adsr1 >> 12) & 0xF;
            v.env_vol -= step;
            const int target = (level * 0x7FFF) / 15;
            if (v.env_vol <= target) {
                v.env_vol = target;
                v.env = EnvState::Sustain;
            }
            break;
        }
        case EnvState::Sustain: {
            const int rate = v.adsr2 & 0x3F;
            const bool decrease = (v.adsr2 & 0x40) != 0;
            const int step = (rate + 1) * 4;
            if (decrease) {
                v.env_vol -= step;
                if (v.env_vol < 0) {
                    v.env_vol = 0;
                    v.env = EnvState::Off;
                }
            } else {
                v.env_vol += step;
                if (v.env_vol > 0x7FFF) {
                    v.env_vol = 0x7FFF;
                }
            }
            break;
        }
        case EnvState::Release: {
            const int rate = (v.adsr2 >> 8) & 0xF;
            const int step = (rate + 1) * 16;
            v.env_vol -= step;
            if (v.env_vol <= 0) {
                v.env_vol = 0;
                v.env = EnvState::Off;
            }
            break;
        }
    }
}

uint16_t SPU::read16(uint32_t addr) {
    addr &= 0x1FFEu;
    if (addr >= 0x1C00u && addr < 0x1D80u) {
        const int v = (addr >> 4) & 0x1F;
        if (v >= kVoices) {
            return 0;
        }
        const Voice& vc = voices_[v];
        switch (addr & 0xFu) {
            case 0x0: return vc.vol_l;
            case 0x2: return vc.vol_r;
            case 0x4: return vc.pitch;
            case 0x6: return static_cast<uint16_t>(vc.start_addr / 8u);
            case 0x8: return vc.adsr1;
            case 0xA: return vc.adsr2;
            case 0xC: return static_cast<uint16_t>(std::min(vc.env_vol, 0x7FFF));
            case 0xE: return static_cast<uint16_t>(vc.repeat_addr / 8u);
            default: return 0;
        }
    }
    switch (addr) {
        case 0x1D80u: return main_vol_l_;
        case 0x1D82u: return main_vol_r_;
        case 0x1D84u: return reverb_vol_l_;
        case 0x1D86u: return reverb_vol_r_;
        case 0x1D88u: return key_on_pending_[0] & 0xFFFFu;
        case 0x1D8Au: return (key_on_pending_[0] >> 16) | (key_on_pending_[1] << 16);
        case 0x1D8Cu: return key_on_pending_[1] & 0xFFFFu;
        case 0x1D8Eu: return (key_on_pending_[1] >> 16) | (key_on_pending_[2] << 16);
        case 0x1D90u: return key_on_pending_[2] & 0xFFFFu;
        case 0x1D94u: return key_off_pending_[0] & 0xFFFFu;
        case 0x1D96u: return (key_off_pending_[0] >> 16) | (key_off_pending_[1] << 16);
        case 0x1D98u: return key_off_pending_[1] & 0xFFFFu;
        case 0x1D9Eu: return (key_off_pending_[1] >> 16) | (key_off_pending_[2] << 16);
        case 0x1DA0u: return key_off_pending_[2] & 0xFFFFu;
        case 0x1DA8u: return 0;
        case 0x1DA6u: return static_cast<uint16_t>(transfer_addr_ / 8u);
        case 0x1DAAu: return ctrl_;
        case 0x1DAEu: return status_;
        case 0x1DB0u: return cd_vol_l_;
        case 0x1DB2u: return cd_vol_r_;
        case 0x1DB4u: return ext_vol_l_;
        case 0x1DB6u: return ext_vol_r_;
        case 0x1DB8u: return static_cast<uint16_t>(main_vol_l_);
        case 0x1DBAu: return static_cast<uint16_t>(main_vol_r_);
        default:
            if (addr >= 0x1DBCu && addr <= 0x1FFEu) {
                LOG_TRACE("SPU", "read reverb reg %03X", addr);
                return 0;
            }
            return 0;
    }
}

void SPU::write16(uint32_t addr, uint16_t value) {
    addr &= 0x1FFEu;
    if (addr >= 0x1C00u && addr < 0x1D80u) {
        const int v = (addr >> 4) & 0x1F;
        if (v >= kVoices) {
            return;
        }
        Voice& vc = voices_[v];
        switch (addr & 0xFu) {
            case 0x0: vc.vol_l = value; break;
            case 0x2: vc.vol_r = value; break;
            case 0x4: vc.pitch = value; break;
            case 0x6: vc.start_addr = addr_from_reg(value); break;
            case 0x8: vc.adsr1 = value; break;
            case 0xA: vc.adsr2 = value; break;
            case 0xC: vc.env_vol = static_cast<int16_t>(value) & 0x7FFF; break;
            case 0xE: vc.repeat_addr = addr_from_reg(value); break;
            default: break;
        }
        return;
    }
    switch (addr) {
        case 0x1D80u: main_vol_l_ = value; return;
        case 0x1D82u: main_vol_r_ = value; return;
        case 0x1D84u: reverb_vol_l_ = value; return;
        case 0x1D86u: reverb_vol_r_ = value; return;
        case 0x1D88u: key_on_pending_[0] |= value; return;
        case 0x1D8Au: key_on_pending_[0] |= static_cast<uint32_t>(value) << 16; return;
        case 0x1D8Cu: key_on_pending_[1] |= value; return;
        case 0x1D8Eu: key_on_pending_[1] |= static_cast<uint32_t>(value) << 16; return;
        case 0x1D90u: key_on_pending_[2] |= value & 0xFFu; return;
        case 0x1D94u: key_off_pending_[0] |= value; return;
        case 0x1D96u: key_off_pending_[0] |= static_cast<uint32_t>(value) << 16; return;
        case 0x1D98u: key_off_pending_[1] |= value; return;
        case 0x1D9Eu: key_off_pending_[1] |= static_cast<uint32_t>(value) << 16; return;
        case 0x1DA0u: key_off_pending_[2] |= value & 0xFFu; return;
        case 0x1DA6u: transfer_addr_ = addr_from_reg(value); return;
        case 0x1DA8u: {
            ram[wrap_ram(transfer_addr_)] = value & 0xFFu;
            ram[wrap_ram(transfer_addr_ + 1)] = value >> 8;
            transfer_addr_ = wrap_ram(transfer_addr_ + 2);
            return;
        }
        case 0x1DAAu:
            ctrl_ = value;
            if ((ctrl_ & 0x8000u) == 0) {
                LOG_DEBUG("SPU", "muted (ctrl=%04X)", ctrl_);
            }
            return;
        case 0x1DAEu: return;
        case 0x1DB0u: cd_vol_l_ = value; return;
        case 0x1DB2u: cd_vol_r_ = value; return;
        case 0x1DB4u: ext_vol_l_ = value; return;
        case 0x1DB6u: ext_vol_r_ = value; return;
        default:
            if (addr >= 0x1DBCu && addr <= 0x1FFEu) {
                LOG_TRACE("SPU", "write reverb reg %03X = %04X", addr, value);
                return;
            }
            LOG_DEBUG("SPU", "write unknown reg %03X = %04X", addr, value);
            return;
    }
}

void SPU::dma_write_word(uint32_t word) {
    ram[wrap_ram(transfer_addr_)] = word & 0xFFu;
    ram[wrap_ram(transfer_addr_ + 1)] = (word >> 8) & 0xFFu;
    ram[wrap_ram(transfer_addr_ + 2)] = (word >> 16) & 0xFFu;
    ram[wrap_ram(transfer_addr_ + 3)] = (word >> 24) & 0xFFu;
    transfer_addr_ = wrap_ram(transfer_addr_ + 4);
}

uint32_t SPU::dma_read_word() {
    const uint32_t word = ram[wrap_ram(transfer_addr_)] |
                          (ram[wrap_ram(transfer_addr_ + 1)] << 8) |
                          (ram[wrap_ram(transfer_addr_ + 2)] << 16) |
                          (ram[wrap_ram(transfer_addr_ + 3)] << 24);
    transfer_addr_ = wrap_ram(transfer_addr_ + 4);
    return word;
}

void SPU::generate_samples(int16_t* out, size_t frames) {
    if ((ctrl_ & 0x8000u) == 0) {
        std::memset(out, 0, frames * 2 * sizeof(int16_t));
        return;
    }
    for (int i = 0; i < kVoices; ++i) {
        const uint32_t mask = 1u << (i % 16);
        if (key_on_pending_[i / 16] & mask) {
            key_on(i);
        }
        if (key_off_pending_[i / 16] & mask) {
            key_off(i);
        }
    }
    std::memset(key_on_pending_, 0, sizeof(key_on_pending_));
    std::memset(key_off_pending_, 0, sizeof(key_off_pending_));
    for (size_t f = 0; f < frames; ++f) {
        int32_t mix_l = 0;
        int32_t mix_r = 0;
        for (int i = 0; i < kVoices; ++i) {
            Voice& v = voices_[i];
            if (v.env == EnvState::Off && v.env_vol == 0) {
                continue;
            }
            if (v.pos >= 28) {
                decode_block(v);
                v.pos = 0;
            }
            advance_envelope(v);
            const int32_t frac = static_cast<int32_t>(v.phase);
            const int32_t s0 = v.samples[std::min(v.pos, 27)];
            const int32_t s1 = v.samples[std::min(v.pos + 1, 27)];
            const int32_t sample = (s0 * (0x1000 - frac) + s1 * frac) >> 12;
            v.phase += v.pitch;
            v.pos += v.phase >> 12;
            v.phase &= 0xFFFu;
            if (v.pos >= 28) {
                v.pos = 28;
            }
            if (v.env_vol <= 0) {
                continue;
            }
            mix_l += (sample * static_cast<int16_t>(v.vol_l) >> 15) * v.env_vol >> 15;
            mix_r += (sample * static_cast<int16_t>(v.vol_r) >> 15) * v.env_vol >> 15;
        }
        mix_l += (cd_audio_l * static_cast<int16_t>(cd_vol_l_)) >> 15;
        mix_r += (cd_audio_r * static_cast<int16_t>(cd_vol_r_)) >> 15;
        out[f * 2] = clamp16((mix_l * static_cast<int16_t>(main_vol_l_)) >> 15);
        out[f * 2 + 1] = clamp16((mix_r * static_cast<int16_t>(main_vol_r_)) >> 15);
    }
}

}  // namespace emups1
