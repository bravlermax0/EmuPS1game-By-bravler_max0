#pragma once

#include <cstdint>
#include <vector>

namespace emups1 {

// Software GPU: 1 MB VRAM (1024x512 16-bit), GP0/GP1 command stream,
// triangle/quad/rectangle rasterizer with CLUT textures, VRAM transfers.
class GPU {
public:
    static constexpr int kVramW = 1024;
    static constexpr int kVramH = 512;

    uint16_t vram[kVramW * kVramH] = {};

    bool display_on = false;
    uint16_t disp_x = 0;
    uint16_t disp_y = 0;
    uint16_t disp_w = 320;
    uint16_t disp_h = 240;

    uint32_t irq = 0;

    struct VramXfer {
        bool active = false;
        int x = 0, y = 0, w = 0, h = 0, cx = 0, cy = 0;
        int rw = 0;  // real width; w may include odd-row padding
    } xfer;

    bool xfer_active() const { return xfer.active; }

    GPU();

    void reset();
    void write_gp0(uint32_t word);
    void write_gp1(uint32_t word);
    uint32_t read_status();
    uint32_t read_gpuread();

private:
    std::vector<uint32_t> params_;
    uint32_t words_needed_ = 0;
    bool collecting_ = false;
    bool collecting_lines_ = false;

    uint32_t gpuread_ = 0;
    bool vram2cpu_active_ = false;
    int v2c_x_ = 0, v2c_y_ = 0, v2c_w_ = 0, v2c_h_ = 0, v2c_px_ = 0, v2c_py_ = 0;

    // drawing state
    uint32_t draw_mode_ = 0;
    int32_t draw_off_x_ = 0;
    int32_t draw_off_y_ = 0;
    uint32_t texpage_ = 0;
    int32_t clip_x1_ = 0, clip_y1_ = 0, clip_x2_ = 1023, clip_y2_ = 511;

    void execute(const std::vector<uint32_t>& p);
    static int gp0_param_count(uint32_t cmd_word);

    void cmd_fill(const std::vector<uint32_t>& p);
    void cmd_draw_polygon(const std::vector<uint32_t>& p);
    void cmd_draw_rect(const std::vector<uint32_t>& p);
    void cmd_cpu_to_vram(const std::vector<uint32_t>& p);
    void cmd_vram_to_vram(const std::vector<uint32_t>& p);
    void cmd_vram_to_cpu(const std::vector<uint32_t>& p);
    void continue_cpu_to_vram(uint32_t word);
    void continue_vram_to_cpu();

    void draw_triangle(int32_t x1, int32_t y1, int32_t x2, int32_t y2,
                       int32_t x3, int32_t y3,
                       uint32_t c1, uint32_t c2, uint32_t c3,
                       bool shade, bool textured,
                       uint32_t uv1, uint32_t uv2, uint32_t uv3,
                       uint32_t clut, uint32_t tpage);
    void draw_rect(int32_t x, int32_t y, int32_t w, int32_t h,
                   uint32_t color, bool textured,
                   int32_t u, int32_t v, uint32_t clut, uint32_t tpage);

    void plot(int32_t x, int32_t y, uint32_t r, uint32_t g, uint32_t b);
    static int32_t sx11(uint32_t v);

    uint32_t sample_tex(uint32_t tpage, uint32_t clut, int32_t u, int32_t v) const;
    static void rgb_from15(uint32_t c, uint32_t& r, uint32_t& g, uint32_t& b);
    static uint16_t rgb_to15(uint32_t r, uint32_t g, uint32_t b);
};

}  // namespace emups1
