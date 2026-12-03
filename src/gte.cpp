#include "gte.hpp"

#include "log.hpp"

#include <algorithm>
#include <cstring>

namespace emups1 {
namespace {

constexpr int64_t kMac0Min = -(1LL << 31);
constexpr int64_t kMac0Max = (1LL << 31) - 1;
constexpr int64_t kMac123Min = -(1LL << 43);
constexpr int64_t kMac123Max = (1LL << 43) - 1;
constexpr int32_t kIr0Min = 0;
constexpr int32_t kIr0Max = 0x1000;
constexpr int32_t kIr123Min = -(1 << 15);
constexpr int32_t kIr123Max = (1 << 15) - 1;

constexpr uint32_t kFlagIr0 = 1u << 12;
constexpr uint32_t kFlagSy2 = 1u << 13;
constexpr uint32_t kFlagSx2 = 1u << 14;
constexpr uint32_t kFlagColorB = 1u << 19;
constexpr uint32_t kFlagColorG = 1u << 20;
constexpr uint32_t kFlagColorR = 1u << 21;
constexpr uint32_t kFlagIr3 = 1u << 22;
constexpr uint32_t kFlagIr2 = 1u << 23;
constexpr uint32_t kFlagIr1 = 1u << 24;
constexpr uint32_t kFlagSzOtz = 1u << 18;
constexpr uint32_t kFlagDivOverflow = 1u << 17;

uint32_t count_leading_bits(uint32_t value) {
    if (value & 0x80000000u) value ^= 0xFFFFFFFFu;
    uint32_t count = 0;
    while (count < 32 && (value & 0x80000000u) == 0) {
        value <<= 1;
        ++count;
    }
    return count;
}

uint32_t leading_zeros(uint32_t value) {
    uint32_t count = 0;
    while (count < 32 && (value & 0x80000000u) == 0) {
        value <<= 1;
        ++count;
    }
    return count;
}

const uint32_t kUnrTable[257] = {
    0xFF, 0xFD, 0xFB, 0xF9, 0xF7, 0xF5, 0xF3, 0xF1, 0xEF, 0xEE, 0xEC, 0xEA, 0xE8, 0xE6, 0xE4, 0xE3,
    0xE1, 0xDF, 0xDD, 0xDC, 0xDA, 0xD8, 0xD6, 0xD5, 0xD3, 0xD1, 0xD0, 0xCE, 0xCD, 0xCB, 0xC9, 0xC8,
    0xC6, 0xC5, 0xC3, 0xC1, 0xC0, 0xBE, 0xBD, 0xBB, 0xBA, 0xB8, 0xB7, 0xB5, 0xB4, 0xB2, 0xB1, 0xB0,
    0xAE, 0xAD, 0xAB, 0xAA, 0xA9, 0xA7, 0xA6, 0xA4, 0xA3, 0xA2, 0xA0, 0x9F, 0x9E, 0x9C, 0x9B, 0x9A,
    0x99, 0x97, 0x96, 0x95, 0x94, 0x92, 0x91, 0x90, 0x8F, 0x8D, 0x8C, 0x8B, 0x8A, 0x89, 0x87, 0x86,
    0x85, 0x84, 0x83, 0x82, 0x81, 0x7F, 0x7E, 0x7D, 0x7C, 0x7B, 0x7A, 0x79, 0x78, 0x77, 0x75, 0x74,
    0x73, 0x72, 0x71, 0x70, 0x6F, 0x6E, 0x6D, 0x6C, 0x6B, 0x6A, 0x69, 0x68, 0x67, 0x66, 0x65, 0x64,
    0x63, 0x62, 0x61, 0x60, 0x5F, 0x5E, 0x5D, 0x5D, 0x5C, 0x5B, 0x5A, 0x59, 0x58, 0x57, 0x56, 0x55,
    0x54, 0x53, 0x53, 0x52, 0x51, 0x50, 0x4F, 0x4E, 0x4D, 0x4D, 0x4C, 0x4B, 0x4A, 0x49, 0x48, 0x48,
    0x47, 0x46, 0x45, 0x44, 0x43, 0x43, 0x42, 0x41, 0x40, 0x3F, 0x3F, 0x3E, 0x3D, 0x3C, 0x3C, 0x3B,
    0x3A, 0x39, 0x39, 0x38, 0x37, 0x36, 0x36, 0x35, 0x34, 0x33, 0x33, 0x32, 0x31, 0x31, 0x30, 0x2F,
    0x2E, 0x2E, 0x2D, 0x2C, 0x2C, 0x2B, 0x2A, 0x2A, 0x29, 0x28, 0x28, 0x27, 0x26, 0x26, 0x25, 0x24,
    0x24, 0x23, 0x22, 0x22, 0x21, 0x20, 0x20, 0x1F, 0x1E, 0x1E, 0x1D, 0x1D, 0x1C, 0x1B, 0x1B, 0x1A,
    0x19, 0x19, 0x18, 0x18, 0x17, 0x16, 0x16, 0x15, 0x15, 0x14, 0x14, 0x13, 0x12, 0x12, 0x11, 0x11,
    0x10, 0x0F, 0x0F, 0x0E, 0x0E, 0x0D, 0x0D, 0x0C, 0x0C, 0x0B, 0x0A, 0x0A, 0x09, 0x09, 0x08, 0x08,
    0x07, 0x07, 0x06, 0x06, 0x05, 0x05, 0x04, 0x04, 0x03, 0x03, 0x02, 0x02, 0x01, 0x01, 0x00, 0x00,
    0x00,
};

}  // namespace

void GTE::reset() {
    std::memset(data, 0, sizeof(data));
    std::memset(ctrl, 0, sizeof(ctrl));
}

uint32_t GTE::read_data(uint32_t reg) {
    if (reg == 15) return data[14];
    if (reg == 28 || reg == 29) {
        const uint32_t r = std::min(data[9] >> 7, 0x1Fu);
        const uint32_t g = std::min(data[10] >> 7, 0x1Fu);
        const uint32_t b = std::min(data[11] >> 7, 0x1Fu);
        return r | (g << 5) | (b << 10);
    }
    return data[reg];
}

void GTE::write_data(uint32_t reg, uint32_t value) {
    switch (reg) {
        case 1: case 3: case 5:
        case 8: case 9: case 10: case 11:
            data[reg] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(value)));
            break;
        case 7: case 16: case 17: case 18: case 19:
            data[reg] = value & 0xFFFFu;
            break;
        case 15:
            data[12] = data[13];
            data[13] = data[14];
            data[14] = value;
            break;
        case 28:
            data[28] = value & 0x7FFFu;
            data[9] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>((value & 0x1Fu) * 0x80)));
            data[10] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(((value >> 5) & 0x1Fu) * 0x80)));
            data[11] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(((value >> 10) & 0x1Fu) * 0x80)));
            break;
        case 30:
            data[30] = value;
            data[31] = count_leading_bits(value);
            break;
        case 29: case 31:
            break;
        default:
            data[reg] = value;
            break;
    }
}

uint32_t GTE::read_ctrl(uint32_t reg) const { return ctrl[reg]; }

void GTE::write_ctrl(uint32_t reg, uint32_t value) {
    if (reg == 31) {
        ctrl[31] = value & 0x7FFFF000u;
        return;
    }
    ctrl[reg] = value;
}

void GTE::update_error() {
    if ((ctrl[31] & 0x7FFFF000u) != 0) ctrl[31] |= 0x80000000u;
}

void GTE::set_mac(int i, int64_t value, int shift) {
    const int64_t lo = (i == 0) ? kMac0Min : kMac123Min;
    const int64_t hi = (i == 0) ? kMac0Max : kMac123Max;
    if (value < lo || value > hi) {
        if (i == 0) {
            ctrl[31] |= (value < 0) ? (1u << 15) : (1u << 16);
        } else {
            ctrl[31] |= (value < 0) ? (1u << (28 - i)) : (1u << (31 - i));
        }
        value = (value < 0) ? lo : hi;
    }
    data[24 + i] = static_cast<uint32_t>(static_cast<int64_t>(value >> shift) & 0xFFFFFFFFu);
}

void GTE::set_ir(int i, int64_t value, bool lm) {
    int64_t min = (i == 0) ? kIr0Min : (lm ? 0 : kIr123Min);
    const int64_t max = (i == 0) ? kIr0Max : kIr123Max;
    if (value < min || value > max) {
        ctrl[31] |= (i == 0) ? kFlagIr0 : (1u << (25 - i));
        value = std::clamp<int64_t>(value, min, max);
    }
    data[8 + i] = static_cast<uint32_t>(static_cast<int32_t>(value));
}

void GTE::set_mac_ir(int i, int64_t value, int shift, bool lm) {
    set_mac(i, value, shift);
    set_ir(i, static_cast<int32_t>(data[24 + i]), lm);
}

void GTE::push_sxy(int32_t x, int32_t y) {
    if (x < -1024 || x > 1023) {
        ctrl[31] |= kFlagSx2;
        x = std::clamp(x, -1024, 1023);
    }
    if (y < -1024 || y > 1023) {
        ctrl[31] |= kFlagSy2;
        y = std::clamp(y, -1024, 1023);
    }
    data[12] = data[13];
    data[13] = data[14];
    data[14] = (static_cast<uint32_t>(x) & 0xFFFFu) | (static_cast<uint32_t>(y) << 16);
}

void GTE::push_sz(int32_t value) {
    if (value < 0 || value > 0xFFFF) {
        ctrl[31] |= kFlagSzOtz;
        value = std::clamp(value, 0, 0xFFFF);
    }
    data[16] = data[17];
    data[17] = data[18];
    data[18] = data[19];
    data[19] = static_cast<uint32_t>(value);
}

void GTE::push_rgb_from_mac() {
    auto sat_rgb = [&](int i, uint32_t flag) -> uint32_t {
        const int32_t v = static_cast<int32_t>(data[24 + i]) >> 4;
        if (v < 0 || v > 0xFF) {
            ctrl[31] |= flag;
            return v < 0 ? 0u : 0xFFu;
        }
        return static_cast<uint32_t>(v);
    };
    const uint32_t r = sat_rgb(1, kFlagColorR);
    const uint32_t g = sat_rgb(2, kFlagColorG);
    const uint32_t b = sat_rgb(3, kFlagColorB);
    const uint32_t c = (data[6] >> 24) & 0xFFu;
    data[20] = data[21];
    data[21] = data[22];
    data[22] = r | (g << 8) | (b << 16) | (c << 24);
}

uint32_t GTE::unr_divide(uint32_t lhs, uint32_t rhs) {
    if (rhs * 2 <= lhs) {
        ctrl[31] |= kFlagDivOverflow;
        return 0x1FFFF;
    }
    const uint32_t shift =
        (rhs == 0) ? 16 : leading_zeros(static_cast<uint32_t>(rhs) << 16);
    lhs <<= shift;
    rhs <<= shift;
    const uint32_t divisor = rhs | 0x8000u;
    const int32_t x = static_cast<int32_t>(0x101 + kUnrTable[((divisor & 0x7FFFu) + 0x40u) >> 7]);
    const int32_t d = ((static_cast<int32_t>(divisor) * -x) + 0x80) >> 8;
    const uint32_t recip = static_cast<uint32_t>(((x * (0x20000 + d)) + 0x80) >> 8);
    const uint64_t result = (static_cast<uint64_t>(lhs) * recip + 0x8000u) >> 16;
    return static_cast<uint32_t>(std::min<uint64_t>(0x1FFFFu, result));
}

int16_t GTE::mat(const uint32_t* base, int r, int c) const {
    const int idx = r * 3 + c;
    const uint32_t w = base[idx / 2];
    return (idx & 1) ? static_cast<int16_t>(w >> 16) : static_cast<int16_t>(w & 0xFFFFu);
}

void GTE::mul_mat_vec(const uint32_t* m, const int16_t v[3], const int32_t t[3],
                      int shift, bool lm) {
    for (int row = 0; row < 3; ++row) {
        int64_t sum = static_cast<int64_t>(t[row]) << 12;
        sum += static_cast<int64_t>(mat(m, row, 0)) * v[0];
        sum += static_cast<int64_t>(mat(m, row, 1)) * v[1];
        sum += static_cast<int64_t>(mat(m, row, 2)) * v[2];
        set_mac_ir(row + 1, sum, shift, lm);
    }
}

void GTE::mul_mat_vec_buggy(const uint32_t* m, const int16_t v[3], const int32_t t[3],
                            int shift, bool lm) {
    for (int row = 0; row < 3; ++row) {
        int64_t part = (static_cast<int64_t>(t[row]) << 12) +
                       static_cast<int64_t>(mat(m, row, 0)) * v[0];
        if (part < kMac123Min || part > kMac123Max) {
            ctrl[31] |= (part < 0) ? (1u << (28 - (row + 1))) : (1u << (31 - (row + 1)));
            part = (part < 0) ? kMac123Min : kMac123Max;
        }
        set_ir(row + 1, static_cast<int32_t>(part >> shift), false);
        const int64_t sum = static_cast<int64_t>(mat(m, row, 1)) * v[1] +
                            static_cast<int64_t>(mat(m, row, 2)) * v[2];
        set_mac_ir(row + 1, sum, shift, lm);
    }
}

void GTE::rtps(int v, int shift, bool lm, bool last) {
    const int32_t vtx = vx(v);
    const int32_t vty = vy(v);
    const int32_t vtz = vz(v);

    int64_t x = (static_cast<int64_t>(static_cast<int32_t>(ctrl[5])) << 12) +
                static_cast<int64_t>(mat(ctrl, 0, 0)) * vtx +
                static_cast<int64_t>(mat(ctrl, 0, 1)) * vty +
                static_cast<int64_t>(mat(ctrl, 0, 2)) * vtz;
    int64_t y = (static_cast<int64_t>(static_cast<int32_t>(ctrl[6])) << 12) +
                static_cast<int64_t>(mat(ctrl, 1, 0)) * vtx +
                static_cast<int64_t>(mat(ctrl, 1, 1)) * vty +
                static_cast<int64_t>(mat(ctrl, 1, 2)) * vtz;
    int64_t z = (static_cast<int64_t>(static_cast<int32_t>(ctrl[7])) << 12) +
                static_cast<int64_t>(mat(ctrl, 2, 0)) * vtx +
                static_cast<int64_t>(mat(ctrl, 2, 1)) * vty +
                static_cast<int64_t>(mat(ctrl, 2, 2)) * vtz;

    set_mac(1, x, shift);
    set_mac(2, y, shift);
    set_mac(3, z, shift);
    set_ir(1, static_cast<int32_t>(data[25]), lm);
    set_ir(2, static_cast<int32_t>(data[26]), lm);
    set_ir(3, static_cast<int64_t>(z) >> 12, false);
    data[11] = static_cast<uint32_t>(
        std::clamp<int64_t>(static_cast<int32_t>(data[27]), lm ? 0 : kIr123Min, kIr123Max));

    push_sz(static_cast<int32_t>(z >> 12));

    const uint32_t n = unr_divide(ctrl[26] & 0xFFFFu, data[19]);
    const int64_t sx = static_cast<int64_t>(n) * static_cast<int32_t>(data[9]) +
                       static_cast<int32_t>(ctrl[24]);
    const int64_t sy = static_cast<int64_t>(n) * static_cast<int32_t>(data[10]) +
                       static_cast<int32_t>(ctrl[25]);
    set_mac(0, sx, 0);
    set_mac(0, sy, 0);
    push_sxy(static_cast<int32_t>(sx >> 16), static_cast<int32_t>(sy >> 16));

    if (last) {
        const int64_t sz = static_cast<int64_t>(n) * static_cast<int16_t>(ctrl[27] & 0xFFFFu) +
                           static_cast<int32_t>(ctrl[28]);
        set_mac(0, sz, 0);
        set_ir(0, sz >> 12, true);
    }
}

void GTE::light_vector(const int16_t v[3], bool lm) {
    for (int row = 0; row < 3; ++row) {
        int64_t sum = static_cast<int64_t>(mat(ctrl + 8, row, 0)) * v[0] +
                      static_cast<int64_t>(mat(ctrl + 8, row, 1)) * v[1] +
                      static_cast<int64_t>(mat(ctrl + 8, row, 2)) * v[2];
        set_mac_ir(row + 1, sum, 12, lm);
    }
}

void GTE::light_color(bool lm) {
    static const int kBase[3] = {13, 14, 15};
    for (int row = 0; row < 3; ++row) {
        int64_t sum = static_cast<int64_t>(static_cast<int32_t>(ctrl[kBase[row]])) << 12;
        sum += static_cast<int64_t>(mat(ctrl + 16, row, 0)) * static_cast<int32_t>(data[9]);
        sum += static_cast<int64_t>(mat(ctrl + 16, row, 1)) * static_cast<int32_t>(data[10]);
        sum += static_cast<int64_t>(mat(ctrl + 16, row, 2)) * static_cast<int32_t>(data[11]);
        set_mac_ir(row + 1, sum, 12, lm);
    }
}

void GTE::color_base(bool lm) {
    const int32_t rgb[3] = {static_cast<int32_t>(data[6] & 0xFFu),
                            static_cast<int32_t>((data[6] >> 8) & 0xFFu),
                            static_cast<int32_t>((data[6] >> 16) & 0xFFu)};
    for (int i = 0; i < 3; ++i) {
        const int64_t x = (static_cast<int64_t>(rgb[i]) * static_cast<int32_t>(data[9 + i])) >> 8;
        set_mac_ir(i + 1, x << 12, 12, lm);
    }
    push_rgb_from_mac();
}

void GTE::interpolate_color(int64_t x1, int64_t x2, int64_t x3, bool lm) {
    const int64_t x[3] = {x1, x2, x3};
    static const int kFc[3] = {21, 22, 23};
    static const uint32_t kB[3] = {kFlagColorR, kFlagColorG, kFlagColorB};
    for (int i = 0; i < 3; ++i) {
        int64_t diff = static_cast<int32_t>(ctrl[kFc[i]]) - x[i];
        if (diff < 0) {
            ctrl[31] |= kB[i];
            diff = lm ? 0 : -0x8000;
        } else if (diff > 0x7FFF) {
            ctrl[31] |= kB[i];
            diff = 0x7FFF;
        }
        const int64_t comp = (x[i] << 12) + static_cast<int64_t>(static_cast<int32_t>(data[8])) * diff;
        set_mac_ir(i + 1, comp, 12, lm);
    }
    push_rgb_from_mac();
}

void GTE::ncs(const int16_t v[3], bool lm) {
    light_vector(v, lm);
    light_color(lm);
    push_rgb_from_mac();
}

void GTE::nccs(const int16_t v[3], bool lm) {
    light_vector(v, lm);
    light_color(lm);
    color_base(lm);
}

void GTE::ncds(const int16_t v[3], bool lm) {
    light_vector(v, lm);
    light_color(lm);
    const int32_t rgb[3] = {static_cast<int32_t>(data[6] & 0xFFu),
                            static_cast<int32_t>((data[6] >> 8) & 0xFFu),
                            static_cast<int32_t>((data[6] >> 16) & 0xFFu)};
    interpolate_color((static_cast<int64_t>(rgb[0]) * static_cast<int32_t>(data[9])) >> 8,
                      (static_cast<int64_t>(rgb[1]) * static_cast<int32_t>(data[10])) >> 8,
                      (static_cast<int64_t>(rgb[2]) * static_cast<int32_t>(data[11])) >> 8, lm);
}

void GTE::dpcs(int32_t r, int32_t g, int32_t b, bool lm) {
    interpolate_color(static_cast<int64_t>(r) << 4, static_cast<int64_t>(g) << 4,
                      static_cast<int64_t>(b) << 4, lm);
}

void GTE::command_mvmva(uint32_t instr) {
    const int shift = (instr & (1u << 19)) ? 12 : 0;
    const bool lm = (instr & (1u << 10)) != 0;
    const int mx = static_cast<int>((instr >> 17) & 3u);
    const int v = static_cast<int>((instr >> 15) & 3u);
    const int cv = static_cast<int>((instr >> 13) & 3u);

    int32_t t[3] = {0, 0, 0};
    static const int kTr[3] = {5, 6, 7};
    static const int kBk[3] = {13, 14, 15};
    static const int kFc[3] = {21, 22, 23};
    if (cv == 0) for (int i = 0; i < 3; ++i) t[i] = static_cast<int32_t>(ctrl[kTr[i]]);
    else if (cv == 1) for (int i = 0; i < 3; ++i) t[i] = static_cast<int32_t>(ctrl[kBk[i]]);
    else if (cv == 2) for (int i = 0; i < 3; ++i) t[i] = static_cast<int32_t>(ctrl[kFc[i]]);

    int16_t vec[3];
    if (v == 3) {
        vec[0] = static_cast<int16_t>(data[9]);
        vec[1] = static_cast<int16_t>(data[10]);
        vec[2] = static_cast<int16_t>(data[11]);
    } else {
        vec[0] = vx(v);
        vec[1] = vy(v);
        vec[2] = vz(v);
    }

    uint32_t buggy[5] = {};
    const uint32_t* m = nullptr;
    if (mx < 3) {
        m = ctrl + mx * 8;
    } else {
        const int16_t r4 = static_cast<int16_t>((data[6] & 0xFFu) << 4);
        buggy[0] = static_cast<uint32_t>(static_cast<uint16_t>(-r4)) |
                   (static_cast<uint32_t>(static_cast<uint16_t>(r4)) << 16);
        buggy[1] = static_cast<uint32_t>(static_cast<uint16_t>(data[8])) |
                   (static_cast<uint32_t>(static_cast<uint16_t>(mat(ctrl, 0, 2))) << 16);
        buggy[2] = static_cast<uint32_t>(static_cast<uint16_t>(mat(ctrl, 0, 2))) |
                   (static_cast<uint32_t>(static_cast<uint16_t>(mat(ctrl, 0, 2))) << 16);
        buggy[3] = static_cast<uint32_t>(static_cast<uint16_t>(mat(ctrl, 1, 1))) |
                   (static_cast<uint32_t>(static_cast<uint16_t>(mat(ctrl, 1, 1))) << 16);
        buggy[4] = static_cast<uint32_t>(static_cast<uint16_t>(mat(ctrl, 1, 1)));
        m = buggy;
    }

    if (cv != 2) {
        mul_mat_vec(m, vec, t, shift, lm);
    } else {
        mul_mat_vec_buggy(m, vec, t, shift, lm);
    }
}

void GTE::execute(uint32_t instr) {
    const uint32_t cmd = instr & 0x3Fu;
    const int shift = (instr & (1u << 19)) ? 12 : 0;
    const bool lm = (instr & (1u << 10)) != 0;
    ctrl[31] &= 0x7FFFF000u;

    switch (cmd) {
        case 0x01:
            rtps(0, shift, lm, true);
            break;
        case 0x30:
            rtps(0, shift, lm, false);
            rtps(1, shift, lm, false);
            rtps(2, shift, lm, true);
            break;
        case 0x06: {
            const int32_t sx0 = static_cast<int16_t>(data[12]);
            const int32_t sy0 = static_cast<int16_t>(data[12] >> 16);
            const int32_t sx1 = static_cast<int16_t>(data[13]);
            const int32_t sy1 = static_cast<int16_t>(data[13] >> 16);
            const int32_t sx2 = static_cast<int16_t>(data[14]);
            const int32_t sy2 = static_cast<int16_t>(data[14] >> 16);
            set_mac(0, static_cast<int64_t>(sx0) * (sy1 - sy2) +
                           static_cast<int64_t>(sx1) * (sy2 - sy0) +
                           static_cast<int64_t>(sx2) * (sy0 - sy1), 0);
            break;
        }
        case 0x0C: {
            const int32_t d1 = mat(ctrl, 0, 0);
            const int32_t d2 = mat(ctrl, 1, 1);
            const int32_t d3 = mat(ctrl, 2, 2);
            const int32_t ir1 = static_cast<int16_t>(data[9]);
            const int32_t ir2 = static_cast<int16_t>(data[10]);
            const int32_t ir3 = static_cast<int16_t>(data[11]);
            set_mac_ir(1, static_cast<int64_t>(ir3) * d2 - static_cast<int64_t>(ir2) * d3, shift, lm);
            set_mac_ir(2, static_cast<int64_t>(ir1) * d3 - static_cast<int64_t>(ir3) * d1, shift, lm);
            set_mac_ir(3, static_cast<int64_t>(ir2) * d1 - static_cast<int64_t>(ir1) * d2, shift, lm);
            break;
        }
        case 0x10: {
            const int32_t r = static_cast<int32_t>(data[6] & 0xFFu);
            const int32_t g = static_cast<int32_t>((data[6] >> 8) & 0xFFu);
            const int32_t b = static_cast<int32_t>((data[6] >> 16) & 0xFFu);
            dpcs(r, g, b, lm);
            break;
        }
        case 0x11:
            interpolate_color(static_cast<int32_t>(data[9]), static_cast<int32_t>(data[10]),
                              static_cast<int32_t>(data[11]), lm);
            break;
        case 0x12:
            command_mvmva(instr);
            break;
        case 0x13: {
            const int16_t vec[3] = {vx(0), vy(0), vz(0)};
            ncds(vec, lm);
            break;
        }
        case 0x14: {
            const int32_t r = static_cast<int32_t>(data[6] & 0xFFu);
            const int32_t g = static_cast<int32_t>((data[6] >> 8) & 0xFFu);
            const int32_t b = static_cast<int32_t>((data[6] >> 16) & 0xFFu);
            interpolate_color((static_cast<int64_t>(r) * static_cast<int32_t>(data[9])) >> 8,
                              (static_cast<int64_t>(g) * static_cast<int32_t>(data[10])) >> 8,
                              (static_cast<int64_t>(b) * static_cast<int32_t>(data[11])) >> 8, lm);
            break;
        }
        case 0x16:
            for (int v = 0; v < 3; ++v) {
                const int16_t vec[3] = {vx(v), vy(v), vz(v)};
                ncds(vec, lm);
            }
            break;
        case 0x1B: {
            const int16_t vec[3] = {vx(0), vy(0), vz(0)};
            nccs(vec, lm);
            break;
        }
        case 0x1C:
            color_base(lm);
            break;
        case 0x1E: {
            const int16_t vec[3] = {vx(0), vy(0), vz(0)};
            ncs(vec, lm);
            break;
        }
        case 0x20:
            for (int v = 0; v < 3; ++v) {
                const int16_t vec[3] = {vx(v), vy(v), vz(v)};
                ncs(vec, lm);
            }
            break;
        case 0x28:
            for (int i = 0; i < 3; ++i) {
                const int64_t sq = static_cast<int64_t>(static_cast<int32_t>(data[9 + i])) *
                                   static_cast<int32_t>(data[9 + i]);
                set_mac_ir(i + 1, sq, shift, lm);
            }
            break;
        case 0x29: {
            const int32_t r = static_cast<int32_t>(data[6] & 0xFFu);
            const int32_t g = static_cast<int32_t>((data[6] >> 8) & 0xFFu);
            const int32_t b = static_cast<int32_t>((data[6] >> 16) & 0xFFu);
            interpolate_color((static_cast<int64_t>(r) * static_cast<int32_t>(data[9])) >> 8,
                              (static_cast<int64_t>(g) * static_cast<int32_t>(data[10])) >> 8,
                              (static_cast<int64_t>(b) * static_cast<int32_t>(data[11])) >> 8, lm);
            break;
        }
        case 0x2A: {
            static const int kFifo[3] = {20, 21, 22};
            for (int i = 0; i < 3; ++i) {
                dpcs(static_cast<int32_t>(data[kFifo[i]] & 0xFFu),
                     static_cast<int32_t>((data[kFifo[i]] >> 8) & 0xFFu),
                     static_cast<int32_t>((data[kFifo[i]] >> 16) & 0xFFu), lm);
            }
            break;
        }
        case 0x2D: case 0x2E: {
            const int64_t sum = (cmd == 0x2D)
                ? static_cast<int64_t>(data[17]) + data[18] + data[19]
                : static_cast<int64_t>(data[16]) + data[17] + data[18] + data[19];
            const uint32_t zsf = ctrl[cmd == 0x2D ? 29 : 30] & 0xFFFFu;
            set_mac(0, sum * static_cast<int16_t>(zsf), 0);
            int32_t otz = static_cast<int32_t>(static_cast<int32_t>(data[24]) >> 12);
            if (otz < 0 || otz > 0xFFFF) {
                ctrl[31] |= kFlagSzOtz;
                otz = std::clamp(otz, 0, 0xFFFF);
            }
            data[7] = static_cast<uint32_t>(otz);
            break;
        }
        case 0x3D:
            for (int i = 0; i < 3; ++i) {
                set_mac_ir(i + 1, static_cast<int64_t>(static_cast<int32_t>(data[8])) *
                                      static_cast<int32_t>(data[9 + i]), 12, lm);
            }
            push_rgb_from_mac();
            break;
        case 0x3E: {
            const int64_t in[3] = {static_cast<int32_t>(data[25]),
                                   static_cast<int32_t>(data[26]),
                                   static_cast<int32_t>(data[27])};
            for (int i = 0; i < 3; ++i) {
                const int64_t comp = (static_cast<int64_t>(static_cast<int32_t>(data[9 + i])) << 12) +
                                     static_cast<int64_t>(static_cast<int32_t>(data[8])) * in[i];
                set_mac_ir(i + 1, comp, 12, lm);
            }
            push_rgb_from_mac();
            break;
        }
        case 0x3F:
            for (int v = 0; v < 3; ++v) {
                const int16_t vec[3] = {vx(v), vy(v), vz(v)};
                nccs(vec, lm);
            }
            break;
        default:
            LOG_TRACE("GTE", "unimplemented command %02X", cmd);
            ctrl[31] |= 0x80000000u;
            break;
    }

    update_error();
}

}  // namespace emups1
