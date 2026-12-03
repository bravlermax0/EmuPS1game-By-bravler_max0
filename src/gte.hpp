#pragma once

#include <cstdint>

namespace emups1 {

// Geometry Transformation Engine (COP2): fixed-point vector math unit used by
// games for 3D transforms, perspective projection and lighting. Register file
// is split into 32 data registers (vectors, FIFOs, accumulators) and 32
// control registers (matrices, screen parameters, FLAG).
class GTE {
public:
    uint32_t data[32] = {};
    uint32_t ctrl[32] = {};

    void reset();

    uint32_t read_data(uint32_t reg);
    void write_data(uint32_t reg, uint32_t value);
    uint32_t read_ctrl(uint32_t reg) const;
    void write_ctrl(uint32_t reg, uint32_t value);

    // Executes a C2D command (6-bit command in instruction bits 5:0).
    void execute(uint32_t instr);

private:
    int16_t vx(int v) const { return static_cast<int16_t>(data[v * 2] & 0xFFFFu); }
    int16_t vy(int v) const { return static_cast<int16_t>(data[v * 2] >> 16); }
    int16_t vz(int v) const { return static_cast<int16_t>(data[v * 2 + 1] & 0xFFFFu); }

    int32_t mac(int i) const { return static_cast<int32_t>(data[24 + i]); }
    void set_mac(int i, int64_t value, int shift);
    void set_ir(int i, int64_t value, bool lm);
    void set_mac_ir(int i, int64_t value, int shift, bool lm);
    void set_mac0(int64_t value);

    void push_sxy(int32_t x, int32_t y);
    void push_sz(int32_t value);
    void push_rgb_from_mac();

    void mul_mat_vec(const uint32_t* m, const int16_t v[3], const int32_t t[3],
                     int shift, bool lm);
    void mul_mat_vec_buggy(const uint32_t* m, const int16_t v[3], const int32_t t[3],
                           int shift, bool lm);
    void rtps(int v, int shift, bool lm, bool last);
    void ncs(const int16_t v[3], bool lm);
    void nccs(const int16_t v[3], bool lm);
    void ncds(const int16_t v[3], bool lm);
    void dpcs(int32_t r, int32_t g, int32_t b, bool lm);
    void interpolate_color(int64_t x1, int64_t x2, int64_t x3, bool lm);
    void command_mvmva(uint32_t instr);
    void update_error();

    int16_t mat(const uint32_t* base, int r, int c) const;
    void light_vector(const int16_t v[3], bool lm);
    void light_color(bool lm);
    void color_base(bool lm);

    uint32_t unr_divide(uint32_t lhs, uint32_t rhs);
};

}  // namespace emups1
