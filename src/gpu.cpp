#include "gpu.hpp"

#include <algorithm>
#include <cstring>

namespace emups1 {

GPU::GPU() {
    reset();
}

void GPU::reset() {
    std::memset(vram, 0, sizeof(vram));
    display_on = false;
    disp_x = disp_y = 0;
    disp_w = 320;
    disp_h = 240;
    irq = 0;
    params_.clear();
    words_needed_ = 0;
    collecting_ = false;
    collecting_lines_ = false;
    vram2cpu_active_ = false;
    draw_mode_ = 0;
    draw_off_x_ = draw_off_y_ = 0;
    texpage_ = 0;
    clip_x1_ = clip_y1_ = 0;
    clip_x2_ = kVramW - 1;
    clip_y2_ = kVramH - 1;
}

int32_t GPU::sx11(uint32_t v) {
    int32_t x = static_cast<int32_t>(v & 0x7FFu);
    if (x & 0x400) {
        x -= 0x800;
    }
    return x;
}

void GPU::rgb_from15(uint32_t c, uint32_t& r, uint32_t& g, uint32_t& b) {
    r = (c & 0x1Fu) * 255 / 31;
    g = ((c >> 5) & 0x1Fu) * 255 / 31;
    b = ((c >> 10) & 0x1Fu) * 255 / 31;
}

uint16_t GPU::rgb_to15(uint32_t r, uint32_t g, uint32_t b) {
    return static_cast<uint16_t>((r * 31 / 255) | ((g * 31 / 255) << 5) |
                                 ((b * 31 / 255) << 10) | 0x8000);
}

void GPU::plot(int32_t x, int32_t y, uint32_t r, uint32_t g, uint32_t b) {
    x += draw_off_x_;
    y += draw_off_y_;
    if (x < clip_x1_ || x > clip_x2_ || y < clip_y1_ || y > clip_y2_) {
        return;
    }
    vram[y * kVramW + x] = rgb_to15(r, g, b);
}

uint32_t GPU::sample_tex(uint32_t tpage, uint32_t clut, int32_t u, int32_t v) const {
    const int tx = static_cast<int>((tpage & 0xFu)) * 64;
    const int ty = static_cast<int>((tpage >> 4) & 1u) * 256;
    const uint32_t bpp = (tpage >> 7) & 3u;
    const int cx = static_cast<int>((clut & 0x3Fu)) * 16;
    const int cy = static_cast<int>((clut >> 6) & 0x1FFu);
    u &= 0xFF;
    v &= 0xFF;

    if (u + tx >= kVramW || v + ty >= kVramH) {
        return 0;
    }
    const uint16_t* row = &vram[(ty + v) * kVramW];

    if (bpp == 0) {
        const uint16_t word = row[tx + (u >> 2)];
        const uint32_t idx = (word >> ((u & 3u) * 4u)) & 0xFu;
        return vram[cy * kVramW + cx + idx];
    }
    if (bpp == 1) {
        const uint16_t word = row[tx + (u >> 1)];
        const uint32_t idx = (word >> ((u & 1u) * 8u)) & 0xFFu;
        return vram[cy * kVramW + cx + idx];
    }
    return row[tx + u];
}

int GPU::gp0_param_count(uint32_t cmd_word) {
    const uint32_t c = cmd_word >> 24;
    if (c == 0x02) return 3;  // cmd(+color) + xy + wh
    if (c == 0x1F) return 0;
    if (c == 0xA0) return 3;  // cmd + xy + wh
    if (c == 0xC0) return 3;  // cmd + xy + wh
    if (c == 0x80) return 4;  // cmd + src + dst + size
    if (c >= 0x20 && c <= 0x3F) {
        const bool quad = (c & 0x08u) != 0;
        const bool tex = (c & 0x04u) != 0;
        const bool shade = (c & 0x10u) != 0;
        const int verts = quad ? 4 : 3;
        return 1 + verts * (shade ? 2 : 1) + (tex ? 1 : 0);
    }
    if (c >= 0x60 && c <= 0x7F) {
        const bool tex = (c & 0x04u) != 0;
        const bool variable = (c & 0x18u) == 0;
        return 2 + (tex ? 1 : 0) + (variable ? 1 : 0);
    }
    return 0;
}

void GPU::write_gp0(uint32_t word) {
    if (xfer.active) {
        continue_cpu_to_vram(word);
        return;
    }
    if (collecting_lines_) {
        if ((word & 0xF000F000u) == 0x50005000u) {
            collecting_lines_ = false;
            params_.clear();
            return;
        }
        params_.push_back(word);
        return;
    }
    if (!collecting_) {
        const uint32_t c = word >> 24;
        if (c >= 0x40 && c <= 0x5F) {
            collecting_lines_ = true;
            params_.assign(1, word);
            return;
        }
        words_needed_ = static_cast<uint32_t>(gp0_param_count(word));
        params_.assign(1, word);
        if (words_needed_ == 0) {
            if ((word >> 24) == 0x1F) {
                irq = 1;
            }
            return;
        }
        collecting_ = true;
        return;
    }
    params_.push_back(word);
    if (params_.size() >= words_needed_) {
        collecting_ = false;
        execute(params_);
        params_.clear();
    }
}

void GPU::execute(const std::vector<uint32_t>& p) {
    const uint32_t c = p[0] >> 24;
    switch (c) {
        case 0x02: cmd_fill(p); break;
        case 0xA0: cmd_cpu_to_vram(p); break;
        case 0xC0: cmd_vram_to_cpu(p); break;
        case 0x80: cmd_vram_to_vram(p); break;
        default:
            if (c >= 0x20 && c <= 0x3F) {
                cmd_draw_polygon(p);
            } else if (c >= 0x60 && c <= 0x7F) {
                cmd_draw_rect(p);
            } else if (c == 0x1F) {
                irq = 1;
            } else if (c >= 0xE0 && c <= 0xEF) {
                switch (c & 0x0F) {
                    case 0x1: draw_mode_ = p[0] & 0x3FF7FFu;
                              texpage_ = draw_mode_ & 0x1FFu; break;
                    case 0x3: clip_x1_ = sx11(p[0] & 0x3FFu);
                              clip_y1_ = sx11((p[0] >> 10) & 0x3FFu); break;
                    case 0x4: clip_x2_ = sx11(p[0] & 0x3FFu);
                              clip_y2_ = sx11((p[0] >> 10) & 0x3FFu); break;
                    case 0x5: draw_off_x_ = sx11(p[0] & 0x3FFu);
                              draw_off_y_ = sx11((p[0] >> 10) & 0x3FFu); break;
                    default: break;
                }
            }
            break;
    }
}

void GPU::cmd_fill(const std::vector<uint32_t>& p) {
    const uint32_t color = p[0] & 0x00FFFFFFu;  // [B][G][R] in bits 0-23
    const uint32_t rr = (color >> 3) & 0x1Fu;
    const uint32_t gg = (color >> 11) & 0x1Fu;
    const uint32_t bb = (color >> 19) & 0x1Fu;
    const int32_t x = sx11(p[1] & 0xFFFFu);
    const int32_t y = sx11(p[1] >> 16);
    const int32_t w = static_cast<int16_t>(p[2] & 0xFFFFu);
    const int32_t h = static_cast<int16_t>(p[2] >> 16);
    const uint16_t value = static_cast<uint16_t>(rr | (gg << 5) | (bb << 10));
    for (int32_t yy = y; yy < y + h; ++yy) {
        if (yy < 0 || yy >= kVramH) continue;
        for (int32_t xx = x; xx < x + w; ++xx) {
            if (xx < 0 || xx >= kVramW) continue;
            vram[yy * kVramW + xx] = value;
        }
    }
}

void GPU::cmd_cpu_to_vram(const std::vector<uint32_t>& p) {
    const int32_t x = sx11(p[1] & 0xFFFFu);
    const int32_t y = sx11(p[1] >> 16);
    int32_t w = static_cast<int16_t>(p[2] & 0xFFFFu);
    int32_t h = static_cast<int16_t>(p[2] >> 16);
    if (w == 0 || h == 0) {
        return;
    }
    const int rw = w;
    if ((w & 1) != 0) {
        ++w;  // odd rows occupy (w+1)/2 halfwords
    }
    xfer = VramXfer{true, x, y, w, h, 0, 0, rw};
}

void GPU::cmd_vram_to_cpu(const std::vector<uint32_t>& p) {
    v2c_x_ = sx11(p[1] & 0xFFFFu);
    v2c_y_ = sx11(p[1] >> 16);
    v2c_w_ = static_cast<int16_t>(p[2] & 0xFFFFu);
    v2c_h_ = static_cast<int16_t>(p[2] >> 16);
    v2c_px_ = 0;
    v2c_py_ = 0;
    vram2cpu_active_ = v2c_w_ > 0 && v2c_h_ > 0;
    gpuread_ = 0;
}

void GPU::cmd_vram_to_vram(const std::vector<uint32_t>& p) {
    const int32_t sx = sx11(p[1] & 0xFFFFu);
    const int32_t sy = sx11(p[1] >> 16);
    const int32_t dx = sx11(p[2] & 0xFFFFu);
    const int32_t dy = sx11(p[2] >> 16);
    int32_t w = static_cast<int16_t>(p[3] & 0xFFFFu);
    int32_t h = static_cast<int16_t>(p[3] >> 16);
    if ((w & 1) != 0) ++w;
    std::vector<uint16_t> tmp;
    tmp.reserve(static_cast<size_t>(w) * h);
    for (int32_t y = 0; y < h; ++y) {
        for (int32_t x = 0; x < w; ++x) {
            tmp.push_back(vram[((sy + y) & (kVramH - 1)) * kVramW + ((sx + x) & (kVramW - 1))]);
        }
    }
    size_t i = 0;
    for (int32_t y = 0; y < h; ++y) {
        for (int32_t x = 0; x < w; ++x) {
            vram[((dy + y) & (kVramH - 1)) * kVramW + ((dx + x) & (kVramW - 1))] = tmp[i++];
        }
    }
}

void GPU::continue_cpu_to_vram(uint32_t word) {
    for (int i = 0; i < 2; ++i) {
        const uint32_t pix = (word >> (i * 16)) & 0xFFFFu;
        if (xfer.cx < xfer.rw) {
            const int dst = ((xfer.y + xfer.cy) & (kVramH - 1)) * kVramW +
                            ((xfer.x + xfer.cx) & (kVramW - 1));
            vram[dst] = static_cast<uint16_t>(pix);
        }
        if (++xfer.cx >= xfer.w) {
            xfer.cx = 0;
            if (++xfer.cy >= xfer.h) {
                xfer.active = false;
                return;
            }
        }
    }
}

uint32_t GPU::read_gpuread() {
    if (!vram2cpu_active_) {
        return gpuread_;
    }
    uint32_t out = 0;
    for (int i = 0; i < 2; ++i) {
        const uint16_t pix = vram[((v2c_y_ + v2c_py_) & (kVramH - 1)) * kVramW +
                                  ((v2c_x_ + v2c_px_) & (kVramW - 1))];
        out |= static_cast<uint32_t>(pix) << (i * 16);
        if (++v2c_px_ >= v2c_w_) {
            v2c_px_ = 0;
            if (++v2c_py_ >= v2c_h_) {
                vram2cpu_active_ = false;
                break;
            }
        }
    }
    gpuread_ = out;
    return out;
}

void GPU::write_gp1(uint32_t word) {
    const uint32_t c = word >> 24;
    switch (c) {
        case 0x00: reset(); break;
        case 0x01: params_.clear(); collecting_ = false; break;
        case 0x02: irq = 0; break;
        case 0x03: display_on = (word & 1u) == 0; break;
        case 0x04: break;
        case 0x05: disp_x = word & 0x3FFu;
                   disp_y = (word >> 10) & 0x1FFu; break;
        case 0x06: { const uint32_t x1 = word & 0xFFFu;
                     const uint32_t x2 = (word >> 12) & 0xFFFu;
                     disp_w = static_cast<uint16_t>((x2 - x1) / 8); break; }
        case 0x07: { const uint32_t y1 = word & 0x3FFu;
                     const uint32_t y2 = (word >> 10) & 0x3FFu;
                     disp_h = static_cast<uint16_t>(y2 - y1); break; }
        case 0x08: { const uint32_t mode = word & 7u;
                     static const uint16_t widths[8] = {320, 320, 512, 512, 640, 640, 368, 368};
                     static const uint16_t heights[8] = {240, 480, 240, 480, 240, 480, 240, 480};
                     disp_w = widths[mode & 7u];
                     disp_h = heights[(word >> 6) & 1u]; break; }
        default: break;
    }
}

uint32_t GPU::read_status() {
    uint32_t s = 0;
    s |= 1u << 27;  // ready to receive commands
    s |= 1u << 26;  // ready to send VRAM to CPU
    s |= 1u << 25;  // ready to receive DMA
    if (display_on) s |= 1u << 23;
    if (irq) s |= 1u << 24;
    s |= ((draw_mode_ & 0x7FFu) << 0) & 0x7FFu;
    s |= 0x14802000u;
    return s;
}

void GPU::cmd_draw_polygon(const std::vector<uint32_t>& p) {
    const uint32_t c = p[0] >> 24;
    const bool quad = (c & 0x08u) != 0;
    const bool tex = (c & 0x04u) != 0;
    const bool shade = (c & 0x10u) != 0;
    const int verts = quad ? 4 : 3;

    uint32_t colors[4] = {p[0] & 0xFFFFFFu, p[0] & 0xFFFFFFu,
                          p[0] & 0xFFFFFFu, p[0] & 0xFFFFFFu};
    uint32_t xy[4] = {0, 0, 0, 0};
    uint32_t uvs[4] = {0, 0, 0, 0};
    uint32_t clut = 0;
    uint32_t tpage = texpage_;

    int idx = 1;
    for (int i = 0; i < verts; ++i) {
        if (shade) {
            colors[i] = p[idx] & 0xFFFFFFu;
            ++idx;
        }
        xy[i] = p[idx];
        if (tex) {
            if (i == 0) {
                clut = xy[i] & 0xFFFFu;
            } else {
                uvs[i] = xy[i] & 0xFFFFu;
            }
        }
        ++idx;
    }
    if (tex) {
        tpage = p[idx] >> 16;
        uvs[verts - 1] = p[idx] & 0xFFFFu;
    }
    if (!tex) {
        uvs[0] = uvs[1] = uvs[2] = uvs[3] = 0;
    }

    const int32_t xs[4] = {sx11(xy[0] & 0xFFFFu), sx11(xy[1] & 0xFFFFu),
                           sx11(xy[2] & 0xFFFFu), sx11(xy[3] & 0xFFFFu)};
    const int32_t ys[4] = {sx11(xy[0] >> 16), sx11(xy[1] >> 16),
                           sx11(xy[2] >> 16), sx11(xy[3] >> 16)};

    draw_triangle(xs[0], ys[0], xs[1], ys[1], xs[2], ys[2],
                  colors[0], colors[1], colors[2], shade, tex,
                  uvs[0], uvs[1], uvs[2], clut, tpage);
    if (quad) {
        draw_triangle(xs[0], ys[0], xs[2], ys[2], xs[3], ys[3],
                      colors[0], colors[2], colors[3], shade, tex,
                      uvs[0], uvs[2], uvs[3], clut, tpage);
    }
}

void GPU::cmd_draw_rect(const std::vector<uint32_t>& p) {
    const uint32_t c = p[0] >> 24;
    const bool tex = (c & 0x04u) != 0;
    const uint32_t color = p[0] & 0xFFFFFFu;
    const int32_t x = sx11(p[1] & 0xFFFFu);
    const int32_t y = sx11(p[1] >> 16);
    int32_t w = 1, h = 1;
    int32_t u = 0, v = 0;
    uint32_t clut = 0;
    uint32_t tpage = texpage_;
    int idx = 2;
    if (tex) {
        u = p[idx] & 0xFF;
        v = (p[idx] >> 8) & 0xFF;
        clut = (p[idx] >> 16) & 0xFFFFu;
        ++idx;
    }
    const bool variable = (c & 0x18u) == 0;
    if (variable) {
        w = static_cast<int16_t>(p[idx] & 0xFFFFu);
        h = static_cast<int16_t>(p[idx] >> 16);
    } else if ((c & 0x18u) == 0x10u) {
        w = h = 8;
    } else if ((c & 0x18u) == 0x18u) {
        w = h = 16;
    }
    draw_rect(x, y, w, h, color, tex, u, v, clut, tpage);
}

void GPU::draw_rect(int32_t x, int32_t y, int32_t w, int32_t h,
                    uint32_t color, bool textured,
                    int32_t u, int32_t v, uint32_t clut, uint32_t tpage) {
    const uint32_t r = color & 0xFFu;
    const uint32_t g = (color >> 8) & 0xFFu;
    const uint32_t b = (color >> 16) & 0xFFu;
    for (int32_t yy = 0; yy < h; ++yy) {
        for (int32_t xx = 0; xx < w; ++xx) {
            if (textured) {
                const uint32_t t = sample_tex(tpage, clut, u + xx, v + yy);
                if (t == 0) continue;
                uint32_t tr, tg, tb;
                rgb_from15(t, tr, tg, tb);
                plot(x + xx, y + yy, tr * r / 127, tg * g / 127, tb * b / 127);
            } else {
                plot(x + xx, y + yy, r, g, b);
            }
        }
    }
}

void GPU::draw_triangle(int32_t x1, int32_t y1, int32_t x2, int32_t y2,
                        int32_t x3, int32_t y3,
                        uint32_t c1, uint32_t c2, uint32_t c3,
                        bool shade, bool textured,
                        uint32_t uv1, uint32_t uv2, uint32_t uv3,
                        uint32_t clut, uint32_t tpage) {
    const int32_t area = (x2 - x1) * (y3 - y1) - (x3 - x1) * (y2 - y1);
    if (area == 0) {
        return;
    }
    const int32_t minx = std::max(std::min({x1, x2, x3}), clip_x1_ - draw_off_x_);
    const int32_t maxx = std::min(std::max({x1, x2, x3}), clip_x2_ - draw_off_x_);
    const int32_t miny = std::max(std::min({y1, y2, y3}), clip_y1_ - draw_off_y_);
    const int32_t maxy = std::min(std::max({y1, y2, y3}), clip_y2_ - draw_off_y_);
    if (minx > maxx || miny > maxy) {
        return;
    }

    const uint32_t r1 = c1 & 0xFFu, g1 = (c1 >> 8) & 0xFFu, b1 = (c1 >> 16) & 0xFFu;
    const uint32_t r2 = c2 & 0xFFu, g2 = (c2 >> 8) & 0xFFu, b2 = (c2 >> 16) & 0xFFu;
    const uint32_t r3 = c3 & 0xFFu, g3 = (c3 >> 8) & 0xFFu, b3 = (c3 >> 16) & 0xFFu;

    const int32_t u1 = uv1 & 0xFF, v1 = (uv1 >> 8) & 0xFF;
    const int32_t u2 = uv2 & 0xFF, v2 = (uv2 >> 8) & 0xFF;
    const int32_t u3 = uv3 & 0xFF, v3 = (uv3 >> 8) & 0xFF;

    const float denom = static_cast<float>(area);
    for (int32_t y = miny; y <= maxy; ++y) {
        for (int32_t x = minx; x <= maxx; ++x) {
            const float fx = static_cast<float>(x);
            const float fy = static_cast<float>(y);
            const float bc0 = ((x2 - fx) * (y3 - fy) - (x3 - fx) * (y2 - fy)) / denom;
            const float bc1 = ((x3 - fx) * (y1 - fy) - (x1 - fx) * (y3 - fy)) / denom;
            const float bc2 = ((x1 - fx) * (y2 - fy) - (x2 - fx) * (y1 - fy)) / denom;
            if (bc0 < 0.0f || bc1 < 0.0f || bc2 < 0.0f) {
                continue;
            }

            uint32_t r = static_cast<uint32_t>(bc0 * r1 + bc1 * r2 + bc2 * r3);
            uint32_t g = static_cast<uint32_t>(bc0 * g1 + bc1 * g2 + bc2 * g3);
            uint32_t b = static_cast<uint32_t>(bc0 * b1 + bc1 * b2 + bc2 * b3);
            if (textured) {
                const int32_t tu = static_cast<int32_t>(bc0 * u1 + bc1 * u2 + bc2 * u3);
                const int32_t tv = static_cast<int32_t>(bc0 * v1 + bc1 * v2 + bc2 * v3);
                const uint32_t t = sample_tex(tpage, clut, tu, tv);
                if (t == 0) {
                    continue;
                }
                uint32_t tr, tg, tb;
                rgb_from15(t, tr, tg, tb);
                if (shade) {
                    r = tr * r / 127;
                    g = tg * g / 127;
                    b = tb * b / 127;
                } else {
                    r = tr;
                    g = tg;
                    b = tb;
                }
            }
            plot(x, y, r, g, b);
        }
    }
}

}  // namespace emups1
