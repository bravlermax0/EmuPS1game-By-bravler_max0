#include "settings.hpp"

#include <SDL_filesystem.h>
#include <SDL_stdinc.h>

#include <cstdio>
#include <fstream>
#include <string>
#include <unordered_map>

namespace emups1 {
namespace {

std::string settings_path() {
    char* base = SDL_GetPrefPath("EmuPS1game", "");
    if (base == nullptr) {
        return "EmuPS1game.ini";
    }
    std::string path = std::string(base) + "settings.ini";
    SDL_free(base);
    return path;
}

}  // namespace

bool Settings::load() {
    std::ifstream file(settings_path());
    if (!file.is_open()) {
        return false;
    }
    std::unordered_map<std::string, std::string> kv;
    std::string line;
    while (std::getline(file, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        kv[line.substr(0, eq)] = line.substr(eq + 1);
    }
    auto get_int = [&](const char* key, int& value) {
        auto it = kv.find(key);
        if (it != kv.end()) {
            value = std::atoi(it->second.c_str());
        }
    };
    auto get_float = [&](const char* key, float& value) {
        auto it = kv.find(key);
        if (it != kv.end()) {
            value = static_cast<float>(std::atof(it->second.c_str()));
        }
    };
    auto get_bool = [&](const char* key, bool& value) {
        auto it = kv.find(key);
        if (it != kv.end()) {
            value = it->second == "1";
        }
    };
    auto get_str = [&](const char* key, std::string& value) {
        auto it = kv.find(key);
        if (it != kv.end()) {
            value = it->second;
        }
    };

    get_int("renderer_mode", renderer_mode);
    get_int("res_scale", res_scale);
    get_int("aspect_mode", aspect_mode);
    get_bool("vsync", vsync);
    get_int("texture_filter", texture_filter);
    get_bool("show_fps", show_fps);
    get_bool("dithering", dithering);
    get_bool("scanlines", scanlines);
    get_bool("widescreen_hack", widescreen_hack);
    get_bool("audio_enabled", audio_enabled);
    get_int("volume", volume);
    get_int("audio_latency", audio_latency);
    get_int("audio_interp", audio_interp);
    get_float("pad_deadzone", pad_deadzone);
    get_float("analog_sensitivity", analog_sensitivity);
    get_int("pad_mode", pad_mode);
    get_int("speed_index", speed_index);
    get_int("frame_skip", frame_skip);
    get_bool("limit_fps", limit_fps);
    get_str("bios_path", bios_path);
    get_str("language", language);
    get_bool("dark_theme", dark_theme);
    get_int("log_level", log_level);
    return true;
}

void Settings::save() const {
    std::ofstream file(settings_path());
    if (!file.is_open()) {
        return;
    }
    auto w_int = [&](const char* key, int value) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%d", value);
        file << key << '=' << buf << '\n';
    };
    auto w_float = [&](const char* key, float value) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%g", static_cast<double>(value));
        file << key << '=' << buf << '\n';
    };
    auto w_bool = [&](const char* key, bool value) {
        file << key << '=' << (value ? '1' : '0') << '\n';
    };
    auto w_str = [&](const char* key, const std::string& value) {
        file << key << '=' << value << '\n';
    };

    w_int("renderer_mode", renderer_mode);
    w_int("res_scale", res_scale);
    w_int("aspect_mode", aspect_mode);
    w_bool("vsync", vsync);
    w_int("texture_filter", texture_filter);
    w_bool("show_fps", show_fps);
    w_bool("dithering", dithering);
    w_bool("scanlines", scanlines);
    w_bool("widescreen_hack", widescreen_hack);
    w_bool("audio_enabled", audio_enabled);
    w_int("volume", volume);
    w_int("audio_latency", audio_latency);
    w_int("audio_interp", audio_interp);
    w_float("pad_deadzone", pad_deadzone);
    w_float("analog_sensitivity", analog_sensitivity);
    w_int("pad_mode", pad_mode);
    w_int("speed_index", speed_index);
    w_int("frame_skip", frame_skip);
    w_bool("limit_fps", limit_fps);
    w_str("bios_path", bios_path);
    w_str("language", language);
    w_int("log_level", log_level);
    w_bool("dark_theme", dark_theme);
}

}  // namespace emups1
