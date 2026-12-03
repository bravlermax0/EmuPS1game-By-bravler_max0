#include "i18n.hpp"

#include <SDL.h>

#include <string>
#include <unordered_map>

namespace emups1 {
namespace {

std::string g_language = "en";

const std::unordered_map<std::string, std::unordered_map<std::string, const char*>>&
translations() {
    static const std::unordered_map<std::string, std::unordered_map<std::string, const char*>> t = {
        {"ru", {
            {"app_title", "EmuPS1game"},
            {"menu_file", "Файл"},
            {"menu_open_game", "Открыть игру..."},
            {"menu_settings", "Настройки"},
            {"menu_exit", "Выход"},
            {"menu_help", "Справка"},
            {"menu_about", "О программе"},
            {"settings_title", "Настройки"},
            {"tab_video", "Видео"},
            {"tab_audio", "Звук"},
            {"tab_input", "Управление"},
            {"tab_emulation", "Эмуляция"},
            {"tab_classic", "Классические"},
            {"tab_ui", "Интерфейс"},
            {"video_renderer", "Рендерер"},
            {"video_res_scale", "Внутреннее разрешение"},
            {"video_aspect", "Соотношение сторон"},
            {"video_vsync", "Вертикальная синхронизация"},
            {"video_texture_filter", "Фильтрация текстур"},
            {"video_show_fps", "Показывать FPS"},
            {"classic_dithering", "Дизеринг (как на PS1)"},
            {"classic_scanlines", "Эффект ЭЛТ (скан-линии)"},
            {"classic_widescreen", "Широкоэкранный хак (16:9)"},
            {"audio_enabled", "Звук включён"},
            {"audio_volume", "Громкость"},
            {"audio_latency", "Задержка звука"},
            {"audio_interp", "Интерполяция звука"},
            {"input_deadzone", "Мёртвая зона стика"},
            {"input_sensitivity", "Чувствительность аналоговых стиков"},
            {"emu_speed", "Скорость эмуляции"},
            {"emu_frame_skip", "Пропуск кадров"},
            {"emu_limit_fps", "Ограничивать 50 FPS (PAL/NTSC)"},
            {"emu_bios", "Файл BIOS (свой дамп)"},
            {"ui_language", "Язык"},
            {"ui_lang_auto", "Как в системе"},
            {"ui_theme", "Тёмная тема"},
            {"status_no_game", "Игра не загружена"},
            {"status_core_wip", "Ядро эмуляции в разработке (Этап 1: CPU MIPS)"},
            {"status_loaded", "Загружено"},
            {"status_no_bios", "BIOS не найден — укажите свой дамп в Настройки > Эмуляция"},
            {"btn_browse", "Обзор..."},
            {"btn_close", "Закрыть"},
            {"dialog_open_game", "Выберите образ игры"},
            {"dialog_bios", "Выберите файл BIOS (scph*.bin)"},
            {"about_text", "EmuPS1game — эмулятор Sony PlayStation 1 на C++/SDL2.\n\nBIOS и образы игр не входят в состав программы.\nИспользуйте собственные дампы с вашей консоли и ваших игр."},
            {"filter_images", "Образы PS1 (*.bin *.cue *.iso *.chd)"},
        }},
        {"en", {
            {"app_title", "EmuPS1game"},
            {"menu_file", "File"},
            {"menu_open_game", "Open game..."},
            {"menu_settings", "Settings"},
            {"menu_exit", "Exit"},
            {"menu_help", "Help"},
            {"menu_about", "About"},
            {"settings_title", "Settings"},
            {"tab_video", "Video"},
            {"tab_audio", "Audio"},
            {"tab_input", "Input"},
            {"tab_emulation", "Emulation"},
            {"tab_classic", "Classic"},
            {"tab_ui", "Interface"},
            {"video_renderer", "Renderer"},
            {"video_res_scale", "Internal resolution"},
            {"video_aspect", "Aspect ratio"},
            {"video_vsync", "VSync"},
            {"video_texture_filter", "Texture filtering"},
            {"video_show_fps", "Show FPS"},
            {"classic_dithering", "Dithering (PS1 style)"},
            {"classic_scanlines", "CRT effect (scanlines)"},
            {"classic_widescreen", "Widescreen hack (16:9)"},
            {"audio_enabled", "Sound enabled"},
            {"audio_volume", "Volume"},
            {"audio_latency", "Audio latency"},
            {"audio_interp", "Audio interpolation"},
            {"input_deadzone", "Stick deadzone"},
            {"input_sensitivity", "Analog stick sensitivity"},
            {"emu_speed", "Emulation speed"},
            {"emu_frame_skip", "Frame skip"},
            {"emu_limit_fps", "Limit to 50 FPS (PAL/NTSC)"},
            {"emu_bios", "BIOS file (your own dump)"},
            {"ui_language", "Language"},
            {"ui_lang_auto", "System default"},
            {"ui_theme", "Dark theme"},
            {"status_no_game", "No game loaded"},
            {"status_core_wip", "Emulation core in development (Stage 1: MIPS CPU)"},
            {"status_loaded", "Loaded"},
            {"status_no_bios", "BIOS not found — set your dump in Settings > Emulation"},
            {"btn_browse", "Browse..."},
            {"btn_close", "Close"},
            {"dialog_open_game", "Select a game image"},
            {"dialog_bios", "Select a BIOS file (scph*.bin)"},
            {"about_text", "EmuPS1game is a Sony PlayStation 1 emulator written in C++/SDL2.\n\nNo BIOS or game images are included.\nUse your own dumps from your console and your own games."},
            {"filter_images", "PS1 images (*.bin *.cue *.iso *.chd)"},
        }},
    };
    return t;
}

}  // namespace

void set_language(const std::string& language) {
    if (language == "auto") {
        g_language = system_language();
    } else {
        g_language = language;
    }
    if (translations().find(g_language) == translations().end()) {
        g_language = "en";
    }
}

std::string current_language() {
    return g_language;
}

std::string system_language() {
    SDL_Locale* locales = SDL_GetPreferredLocales();
    if (locales != nullptr) {
        std::string lang = locales[0].language != nullptr ? locales[0].language : "en";
        SDL_free(locales);
        return lang;
    }
    return "en";
}

const char* tr(const char* key) {
    const auto& t = translations();
    auto lang_it = t.find(g_language);
    if (lang_it != t.end()) {
        auto key_it = lang_it->second.find(key);
        if (key_it != lang_it->second.end()) {
            return key_it->second;
        }
    }
    auto en_it = t.find("en");
    if (en_it != t.end()) {
        auto key_it = en_it->second.find(key);
        if (key_it != en_it->second.end()) {
            return key_it->second;
        }
    }
    return key;
}

}  // namespace emups1
