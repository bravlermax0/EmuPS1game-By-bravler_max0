#pragma once

#include <string>

namespace emups1 {

struct Settings {
    int renderer_mode = 0;
    int res_scale = 1;
    int aspect_mode = 0;
    bool vsync = true;
    int texture_filter = 0;
    bool show_fps = true;

    bool dithering = true;
    bool scanlines = false;
    bool widescreen_hack = false;

    bool audio_enabled = true;
    int volume = 80;
    int audio_latency = 1;
    int audio_interp = 1;

    float pad_deadzone = 0.15f;
    float analog_sensitivity = 1.0f;
    int pad_mode = 0;  // 0 = digital, 1 = analog (DualShock)

    int speed_index = 1;
    int frame_skip = 0;
    bool limit_fps = true;
    std::string bios_path;

    std::string language = "auto";
    bool dark_theme = true;

    int log_level = 1;  // 0=Trace 1=Debug 2=Info 3=Warn 4=Error

    bool load();
    void save() const;
};

}  // namespace emups1
