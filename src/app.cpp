#include "app.hpp"

#include <SDL.h>
#include <SDL_gamecontroller.h>

#include "backends/imgui_impl_sdl2.h"
#include "backends/imgui_impl_sdlrenderer2.h"
#include "imgui.h"

#include "emulator.hpp"
#include "gpu.hpp"
#include "i18n.hpp"
#include "log.hpp"
#include "icon.hpp"
#include "loader.hpp"
#include "settings.hpp"

#include <cstdio>
#include <vector>

namespace emups1 {
namespace {

constexpr const char* kAppTitle = "EmuPS1game";
constexpr int kWindowWidth = 960;
constexpr int kWindowHeight = 640;

const char* kRendererNames[] = {"Auto", "Direct3D/OpenGL (accelerated)", "Software"};
const char* kAspectNames[] = {"4:3", "16:9", "Stretch"};
const char* kFilterNames[] = {"Nearest (pixel-perfect)", "Linear (smooth)"};
const char* kLatencyNames[] = {"Low", "Normal", "High"};
const char* kInterpNames[] = {"None (classic)", "Gaussian", "Cubic", "Nearest"};
const char* kSpeedNames[] = {"0.5x", "1x", "1.5x", "2x", "4x"};
const int kSpeedValues[] = {0, 1, 2, 3, 4};

struct AppState {
    Settings settings;
    GameInfo game;
    Emulator emu;
    SDL_Texture* emu_tex = nullptr;
    bool emu_has_frame = false;
    bool show_settings = false;
    bool show_about = false;
};

void update_emu_texture(AppState& state) {
    if (state.emu_tex == nullptr) {
        return;
    }
    const GPU& gpu = state.emu.gpu;
    static std::vector<uint32_t> rgba;
    rgba.resize(static_cast<size_t>(GPU::kVramW) * GPU::kVramH);
    for (size_t i = 0; i < rgba.size(); ++i) {
        const uint16_t c = gpu.vram[i];
        const uint32_t r = (c & 0x1Fu) * 255u / 31u;
        const uint32_t g = ((c >> 5) & 0x1Fu) * 255u / 31u;
        const uint32_t b = ((c >> 10) & 0x1Fu) * 255u / 31u;
        rgba[i] = 0xFF000000u | (b << 16) | (g << 8) | r;
    }
    SDL_UpdateTexture(state.emu_tex, nullptr, rgba.data(),
                      static_cast<int>(GPU::kVramW * sizeof(uint32_t)));
    state.emu_has_frame = true;
}

ImVec2 emu_screen_size(const AppState& state) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImVec2 avail = vp->WorkSize;
    avail.y -= 140.0f;
    if (avail.y < 60.0f) {
        avail.y = 60.0f;
    }
    float ratio = static_cast<float>(state.emu.gpu.disp_w) /
                  static_cast<float>(state.emu.gpu.disp_h);
    if (ratio <= 0.0f || state.emu.gpu.disp_h == 0) {
        ratio = 4.0f / 3.0f;
    }
    if (state.settings.aspect_mode == 0) {
        ratio = 4.0f / 3.0f;
    } else if (state.settings.aspect_mode == 1) {
        ratio = 16.0f / 9.0f;
    }
    float w = avail.x;
    float h = w / ratio;
    if (h > avail.y) {
        h = avail.y;
        w = h * ratio;
    }
    return ImVec2(w, h);
}

void draw_settings_window(AppState& state) {
    if (!state.show_settings) {
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(560.0f, 480.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(tr("settings_title"), &state.show_settings)) {
        ImGui::End();
        return;
    }
    Settings& s = state.settings;

    if (ImGui::BeginTabBar("settings_tabs")) {
        if (ImGui::BeginTabItem(tr("tab_video"))) {
            ImGui::Combo(tr("video_renderer"), &s.renderer_mode, kRendererNames, IM_ARRAYSIZE(kRendererNames));
            int scale = s.res_scale;
            if (ImGui::SliderInt(tr("video_res_scale"), &scale, 1, 8, "%dx")) {
                s.res_scale = scale;
            }
            ImGui::Combo(tr("video_aspect"), &s.aspect_mode, kAspectNames, IM_ARRAYSIZE(kAspectNames));
            ImGui::Checkbox(tr("video_vsync"), &s.vsync);
            ImGui::Combo(tr("video_texture_filter"), &s.texture_filter, kFilterNames, IM_ARRAYSIZE(kFilterNames));
            ImGui::Checkbox(tr("video_show_fps"), &s.show_fps);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(tr("tab_audio"))) {
            ImGui::Checkbox(tr("audio_enabled"), &s.audio_enabled);
            int volume = s.volume;
            if (ImGui::SliderInt(tr("audio_volume"), &volume, 0, 100, "%d%%")) {
                s.volume = volume;
            }
            ImGui::Combo(tr("audio_latency"), &s.audio_latency, kLatencyNames, IM_ARRAYSIZE(kLatencyNames));
            ImGui::Combo(tr("audio_interp"), &s.audio_interp, kInterpNames, IM_ARRAYSIZE(kInterpNames));
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(tr("tab_input"))) {
            float deadzone = s.pad_deadzone;
            if (ImGui::SliderFloat(tr("input_deadzone"), &deadzone, 0.0f, 0.5f, "%.2f")) {
                s.pad_deadzone = deadzone;
            }
            float sensitivity = s.analog_sensitivity;
            if (ImGui::SliderFloat(tr("input_sensitivity"), &sensitivity, 0.5f, 2.0f, "%.2fx")) {
                s.analog_sensitivity = sensitivity;
            }
            ImGui::Separator();
            ImGui::TextDisabled("Game devices: %d", SDL_NumJoysticks());
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(tr("tab_emulation"))) {
            ImGui::Combo(tr("emu_speed"), &s.speed_index, kSpeedNames, IM_ARRAYSIZE(kSpeedNames));
            int skip = s.frame_skip;
            if (ImGui::SliderInt(tr("emu_frame_skip"), &skip, 0, 4, "%d")) {
                s.frame_skip = skip;
            }
            ImGui::Checkbox(tr("emu_limit_fps"), &s.limit_fps);
            ImGui::Separator();
            ImGui::TextUnformatted(tr("emu_bios"));
            ImGui::InputText("##bios_path", s.bios_path.data(), s.bios_path.capacity() + 1,
                             ImGuiInputTextFlags_ReadOnly);
            ImGui::SameLine();
            if (ImGui::Button(tr("btn_browse"))) {
                const std::string path =
                    open_file_dialog(tr("dialog_bios"), "BIOS (*.bin)\0*.bin\0All files\0*.*\0");
                if (!path.empty()) {
                    s.bios_path = path;
                    state.emu.load_bios(path);
                }
            }
            if (s.bios_path.empty()) {
                ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "%s", tr("status_no_bios"));
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(tr("tab_classic"))) {
            ImGui::Checkbox(tr("classic_dithering"), &s.dithering);
            ImGui::Checkbox(tr("classic_scanlines"), &s.scanlines);
            ImGui::Checkbox(tr("classic_widescreen"), &s.widescreen_hack);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(tr("tab_ui"))) {
            const auto& langs = available_languages();
            int lang_index = 0;
            for (size_t i = 0; i < langs.size(); ++i) {
                if (s.language == langs[i].first) {
                    lang_index = static_cast<int>(i);
                }
            }
            if (ImGui::BeginCombo(tr("ui_language"),
                                  lang_index == 0 ? tr("ui_lang_auto") : langs[lang_index].second)) {
                for (size_t i = 0; i < langs.size(); ++i) {
                    const char* label = i == 0 ? tr("ui_lang_auto") : langs[i].second;
                    const bool selected = static_cast<int>(i) == lang_index;
                    if (ImGui::Selectable(label, selected) && !selected) {
                        s.language = langs[i].first;
                        set_language(s.language);
                    }
                    if (selected) {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::Checkbox(tr("ui_theme"), &s.dark_theme);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    ImGui::Separator();
    if (ImGui::Button(tr("btn_close"))) {
        state.show_settings = false;
    }
    ImGui::End();
}

void draw_emulation_menu(AppState& state) {
    if (!ImGui::BeginMenu(tr("menu_emulation"))) {
        return;
    }
    const bool has_bios = state.emu.bios_loaded();
    if (ImGui::MenuItem(tr("emu_start"), nullptr, false, has_bios && !state.emu.running)) {
        state.emu.running = true;
    }
    if (ImGui::MenuItem(tr("emu_pause"), nullptr, false, state.emu.running)) {
        state.emu.running = false;
    }
    if (ImGui::MenuItem(tr("emu_reset"), nullptr, false, has_bios)) {
        state.emu.reset();
    }
    if (ImGui::MenuItem(tr("emu_step"), nullptr, false, has_bios && !state.emu.running)) {
        state.emu.cpu.step();
    }
    ImGui::EndMenu();
}

void draw_main_content(AppState& state) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::Begin("##main", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings);

    if (state.emu.bios_loaded()) {
        ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.4f, 1.0f), "%s",
                           tr("status_bios_ok"));
        ImGui::SameLine();
        ImGui::TextDisabled("(%s)", state.emu.bios_path_used.c_str());
    } else {
        ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "%s",
                           tr("status_bios_missing"));
        ImGui::SameLine();
        ImGui::TextDisabled("- %s", tr("status_no_bios"));
    }

    if (state.game.valid) {
        ImGui::Text("%s: %s", tr("status_loaded"), state.game.name.c_str());
        ImGui::TextDisabled("Format: %s", state.game.format.c_str());
    } else {
        ImGui::TextDisabled("%s", tr("status_no_game"));
    }

    ImGui::Separator();
    if (state.emu.bios_loaded()) {
        ImGui::Text("%s", state.emu.running ? tr("status_running") : tr("status_paused"));
        ImGui::Text("%s: 0x%08X", tr("status_pc"), state.emu.cpu.pc);
        ImGui::Text("%s: %llu", tr("status_instr"),
                    static_cast<unsigned long long>(state.emu.cpu.instr_count));
    }
    ImGui::Separator();
    if (state.emu_has_frame && state.emu_tex != nullptr) {
        const ImVec2 size = emu_screen_size(state);
        ImGui::Image(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(state.emu_tex)),
                     size);
    }
    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.5f, 0.7f, 1.0f, 1.0f), "%s", tr("status_core_wip"));
    ImGui::End();
    ImGui::PopStyleVar();
}

int run() {
    Log::open("emups1.log");
    LOG_INFO("APP", "EmuPS1game starting");
    AppState state;
    state.settings.load();
    Log::set_level(static_cast<LogLevel>(state.settings.log_level));
    LOG_INFO("APP", "settings loaded (log_level=%d)", state.settings.log_level);
    set_language(state.settings.language);
    if (!state.settings.bios_path.empty()) {
        state.emu.load_bios(state.settings.bios_path);
    }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    Uint32 window_flags = SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE;
    if (state.settings.vsync) {
        SDL_SetHint(SDL_HINT_RENDER_VSYNC, "1");
    }
    SDL_Window* window = SDL_CreateWindow(
        kAppTitle, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        kWindowWidth, kWindowHeight, window_flags);
    if (window == nullptr) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    apply_window_icon(window);

    SDL_Renderer* renderer = SDL_CreateRenderer(
        window, -1,
        state.settings.renderer_mode == 2
            ? SDL_RENDERER_SOFTWARE
            : SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (renderer == nullptr) {
        std::fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    SDL_Texture* emu_tex = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING,
        GPU::kVramW, GPU::kVramH);
    state.emu_tex = emu_tex;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;

    ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer2_Init(renderer);

    bool running = true;
    while (running) {
        const Uint32 frame_start = SDL_GetTicks();
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL2_ProcessEvent(&event);
            if (event.type == SDL_QUIT) {
                running = false;
            }
        }

        ImGui_ImplSDLRenderer2_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();

        if (ImGui::BeginMainMenuBar()) {
            if (ImGui::BeginMenu(tr("menu_file"))) {
                if (ImGui::MenuItem(tr("menu_open_game"))) {
                    const std::string path = open_file_dialog(
                        tr("dialog_open_game"), "PS1 images\0*.bin;*.cue;*.iso;*.chd\0All files\0*.*\0");
                    if (!path.empty()) {
                        LOG_INFO("APP", "game image selected: %s", path.c_str());
                        const GameInfo info = detect_game(path);
                        if (info.valid) {
                            state.game = info;
                            state.emu.load_disc(path);
                        } else {
                            LOG_WARN("APP", "image not recognized: %s", path.c_str());
                        }
                    }
                }
                ImGui::Separator();
                if (ImGui::MenuItem(tr("menu_settings"))) {
                    state.show_settings = true;
                }
                ImGui::Separator();
                if (ImGui::MenuItem(tr("menu_exit"))) {
                    running = false;
                }
                ImGui::EndMenu();
            }
            draw_emulation_menu(state);
            if (ImGui::BeginMenu(tr("menu_help"))) {
                if (ImGui::MenuItem(tr("menu_about"))) {
                    state.show_about = true;
                }
                ImGui::EndMenu();
            }
            if (state.settings.show_fps) {
                ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 90.0f);
                ImGui::Text("FPS: %.1f", io.Framerate);
            }
            ImGui::EndMainMenuBar();
        }

        if (state.settings.dark_theme) {
            ImGui::StyleColorsDark();
        } else {
            ImGui::StyleColorsLight();
        }

        draw_main_content(state);
        draw_settings_window(state);

        if (state.emu.bios_loaded() && state.emu.running) {
            state.emu.frame();
            update_emu_texture(state);
        }

        if (state.show_about) {
            ImGui::OpenPopup(tr("menu_about"));
            state.show_about = false;
        }
        if (ImGui::BeginPopupModal(tr("menu_about"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted(tr("about_text"));
            if (ImGui::Button(tr("btn_close"))) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        ImGui::Render();
        SDL_SetRenderDrawColor(renderer, 20, 20, 36, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), renderer);
        SDL_RenderPresent(renderer);

        if (state.settings.limit_fps) {
            const Uint32 elapsed = SDL_GetTicks() - frame_start;
            if (elapsed < 16) {
                SDL_Delay(16 - elapsed);
            }
        }
    }

    state.settings.save();
    LOG_INFO("APP", "shutting down");
    Log::close();
    ImGui_ImplSDLRenderer2_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    if (emu_tex != nullptr) {
        SDL_DestroyTexture(emu_tex);
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

}  // namespace

int run_app(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    return run();
}

}  // namespace emups1
