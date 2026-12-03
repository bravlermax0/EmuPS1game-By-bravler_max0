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

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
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

struct AudioBridge {
    SPU* spu = nullptr;
    Settings* settings = nullptr;
};

void audio_callback(void* userdata, Uint8* stream, int len) {
    auto* bridge = static_cast<AudioBridge*>(userdata);
    int16_t* out = reinterpret_cast<int16_t*>(stream);
    const int frames = len / static_cast<int>(2 * sizeof(int16_t));
    if (bridge == nullptr || bridge->spu == nullptr) {
        std::memset(stream, 0, len);
        return;
    }
    bridge->spu->generate_samples(out, static_cast<size_t>(frames));
    const int volume = (bridge->settings != nullptr && bridge->settings->audio_enabled)
                           ? bridge->settings->volume : 0;
    if (volume >= 100) {
        return;
    }
    const int scaled = (volume << 7) / 100;
    for (int i = 0; i < frames * 2; ++i) {
        out[i] = static_cast<int16_t>((out[i] * scaled) >> 7);
    }
}

struct AppState {
    Settings settings;
    GameInfo game;
    Emulator emu;
    SDL_Texture* emu_tex = nullptr;
    int disp_x = 0;
    int disp_y = 0;
    int disp_w = 320;
    int disp_h = 240;
    int applied_filter = -1;
    bool emu_has_frame = false;
    bool show_settings = false;
    bool show_about = false;
};

void update_emu_texture(AppState& state) {
    if (state.emu_tex == nullptr) {
        return;
    }
    const GPU& gpu = state.emu.gpu;
    int x = gpu.disp_x;
    int y = gpu.disp_y;
    int w = gpu.disp_w;
    int h = gpu.disp_h;
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > GPU::kVramW || y + h > GPU::kVramH) {
        x = 0;
        y = 0;
        w = GPU::kVramW;
        h = GPU::kVramH;
    }
    static std::vector<uint32_t> rgba;
    rgba.resize(static_cast<size_t>(w) * h);
    for (int row = 0; row < h; ++row) {
        const uint16_t* src = &gpu.vram[static_cast<size_t>(y + row) * GPU::kVramW + x];
        uint32_t* dst = &rgba[static_cast<size_t>(row) * w];
        for (int col = 0; col < w; ++col) {
            const uint16_t c = src[col];
            const uint32_t r = (c & 0x1Fu) * 255u / 31u;
            const uint32_t g = ((c >> 5) & 0x1Fu) * 255u / 31u;
            const uint32_t b = ((c >> 10) & 0x1Fu) * 255u / 31u;
            dst[col] = 0xFF000000u | (b << 16) | (g << 8) | r;
        }
    }
    SDL_Rect dst_rect{0, 0, w, h};
    SDL_UpdateTexture(state.emu_tex, &dst_rect, rgba.data(), w * sizeof(uint32_t));
    state.disp_x = x;
    state.disp_y = y;
    state.disp_w = w;
    state.disp_h = h;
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

void apply_pad_button(AppState& state, int button, bool down) {
    state.emu.pads.set_button(button, down);
}

bool handle_key_event(AppState& state, const SDL_KeyboardEvent& key, bool down) {
    switch (key.keysym.sym) {
        case SDLK_UP: apply_pad_button(state, Controllers::kUp, down); return true;
        case SDLK_DOWN: apply_pad_button(state, Controllers::kDown, down); return true;
        case SDLK_LEFT: apply_pad_button(state, Controllers::kLeft, down); return true;
        case SDLK_RIGHT: apply_pad_button(state, Controllers::kRight, down); return true;
        case SDLK_z: apply_pad_button(state, Controllers::kCross, down); return true;
        case SDLK_x: apply_pad_button(state, Controllers::kSquare, down); return true;
        case SDLK_s: apply_pad_button(state, Controllers::kCircle, down); return true;
        case SDLK_a: apply_pad_button(state, Controllers::kTriangle, down); return true;
        case SDLK_q: apply_pad_button(state, Controllers::kL1, down); return true;
        case SDLK_e: apply_pad_button(state, Controllers::kR1, down); return true;
        case SDLK_1: apply_pad_button(state, Controllers::kL2, down); return true;
        case SDLK_3: apply_pad_button(state, Controllers::kR2, down); return true;
        case SDLK_RETURN: apply_pad_button(state, Controllers::kStart, down); return true;
        case SDLK_BACKSPACE: apply_pad_button(state, Controllers::kSelect, down); return true;
        default: return false;
    }
}

void handle_controller_button(AppState& state, Uint8 button, bool down) {
    switch (button) {
        case SDL_CONTROLLER_BUTTON_A: apply_pad_button(state, Controllers::kCross, down); break;
        case SDL_CONTROLLER_BUTTON_B: apply_pad_button(state, Controllers::kCircle, down); break;
        case SDL_CONTROLLER_BUTTON_X: apply_pad_button(state, Controllers::kSquare, down); break;
        case SDL_CONTROLLER_BUTTON_Y: apply_pad_button(state, Controllers::kTriangle, down); break;
        case SDL_CONTROLLER_BUTTON_START: apply_pad_button(state, Controllers::kStart, down); break;
        case SDL_CONTROLLER_BUTTON_BACK: apply_pad_button(state, Controllers::kSelect, down); break;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: apply_pad_button(state, Controllers::kL1, down); break;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: apply_pad_button(state, Controllers::kR1, down); break;
        case SDL_CONTROLLER_BUTTON_LEFTSTICK: apply_pad_button(state, Controllers::kL3, down); break;
        case SDL_CONTROLLER_BUTTON_RIGHTSTICK: apply_pad_button(state, Controllers::kR3, down); break;
        case SDL_CONTROLLER_BUTTON_DPAD_UP: apply_pad_button(state, Controllers::kUp, down); break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: apply_pad_button(state, Controllers::kDown, down); break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: apply_pad_button(state, Controllers::kLeft, down); break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: apply_pad_button(state, Controllers::kRight, down); break;
        default: break;
    }
}

void handle_controller_axis(AppState& state, Uint8 axis, int16_t raw) {
    int stick = -1;
    int trig = -1;
    switch (axis) {
        case SDL_CONTROLLER_AXIS_LEFTX: stick = 0; break;
        case SDL_CONTROLLER_AXIS_LEFTY: stick = 1; break;
        case SDL_CONTROLLER_AXIS_RIGHTX: stick = 2; break;
        case SDL_CONTROLLER_AXIS_RIGHTY: stick = 3; break;
        case SDL_CONTROLLER_AXIS_TRIGGERLEFT: trig = Controllers::kL2; break;
        case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: trig = Controllers::kR2; break;
        default: return;
    }
    if (trig >= 0) {
        apply_pad_button(state, trig, raw > 8000);
        return;
    }
    const int deadzone = static_cast<int>(state.settings.pad_deadzone * 32767.0f);
    if (std::abs(static_cast<int>(raw)) < deadzone) {
        state.emu.pads.set_axis(stick, 0x80);
        return;
    }
    const float sens = state.settings.analog_sensitivity;
    float norm = static_cast<float>(raw) / 32767.0f * sens;
    norm = std::max(-1.0f, std::min(1.0f, norm));
    const uint8_t value = static_cast<uint8_t>(std::lround(128.0f + norm * 127.0f));
    state.emu.pads.set_axis(stick, value);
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
            const char* pad_modes[] = {tr("pad_digital"), tr("pad_analog")};
            ImGui::Combo(tr("input_pad_mode"), &s.pad_mode, pad_modes, IM_ARRAYSIZE(pad_modes));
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
        const ImVec2 uv0(static_cast<float>(state.disp_x) / GPU::kVramW,
                         static_cast<float>(state.disp_y) / GPU::kVramH);
        const ImVec2 uv1(static_cast<float>(state.disp_x + state.disp_w) / GPU::kVramW,
                         static_cast<float>(state.disp_y + state.disp_h) / GPU::kVramH);
        ImGui::Image(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(state.emu_tex)),
                     size, uv0, uv1);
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

    AudioBridge audio_bridge;
    audio_bridge.spu = &state.emu.spu;
    audio_bridge.settings = &state.settings;
    SDL_AudioSpec audio_want{};
    audio_want.freq = 44100;
    audio_want.format = AUDIO_S16SYS;
    audio_want.channels = 2;
    audio_want.samples = 512 << std::min(std::max(state.settings.audio_latency, 0), 2);
    audio_want.callback = audio_callback;
    audio_want.userdata = &audio_bridge;
    SDL_AudioSpec audio_have{};
    const SDL_AudioDeviceID audio_dev = SDL_OpenAudioDevice(nullptr, 0, &audio_want, &audio_have, 0);
    if (audio_dev == 0) {
        LOG_WARN("APP", "failed to open audio device: %s", SDL_GetError());
    } else {
        LOG_INFO("APP", "audio device opened: %d Hz, %d frames buffer", audio_have.freq, audio_have.samples);
        SDL_PauseAudioDevice(audio_dev, 1);
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;

    ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer2_Init(renderer);

    static constexpr double kSpeedMultipliers[] = {0.5, 1.0, 1.5, 2.0, 4.0};
    static constexpr double kFrameDuration = 1.0 / 60.0;
    Uint64 perf_last = SDL_GetPerformanceCounter();
    double accumulator = 0.0;
    int frames_since_update = 0;

    bool running = true;
    while (running) {
        const Uint64 perf_now = SDL_GetPerformanceCounter();
        const double dt = static_cast<double>(perf_now - perf_last) /
                          static_cast<double>(SDL_GetPerformanceFrequency());
        perf_last = perf_now;

        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL2_ProcessEvent(&event);
            if (event.type == SDL_QUIT) {
                running = false;
            } else if (event.type == SDL_CONTROLLERDEVICEADDED) {
                SDL_GameControllerOpen(event.cdevice.which);
            } else if (event.type == SDL_CONTROLLERDEVICEREMOVED) {
                SDL_GameControllerClose(SDL_GameControllerFromInstanceID(event.cdevice.which));
            } else if (event.type == SDL_CONTROLLERBUTTONDOWN) {
                handle_controller_button(state, event.cbutton.button, true);
            } else if (event.type == SDL_CONTROLLERBUTTONUP) {
                handle_controller_button(state, event.cbutton.button, false);
            } else if (event.type == SDL_CONTROLLERAXISMOTION) {
                handle_controller_axis(state, event.caxis.axis, event.caxis.value);
            } else if (!ImGui::GetIO().WantCaptureKeyboard) {
                if (event.type == SDL_KEYDOWN && !event.key.repeat) {
                    handle_key_event(state, event.key, true);
                } else if (event.type == SDL_KEYUP) {
                    handle_key_event(state, event.key, false);
                }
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

        state.emu.pads.pad_mode = state.settings.pad_mode;
        if (state.applied_filter != state.settings.texture_filter) {
            state.applied_filter = state.settings.texture_filter;
            if (emu_tex != nullptr) {
                SDL_SetTextureScaleMode(emu_tex, state.settings.texture_filter == 1
                                                    ? SDL_ScaleModeLinear
                                                    : SDL_ScaleModeNearest);
            }
        }
        if (audio_dev != 0) {
            SDL_PauseAudioDevice(audio_dev, state.emu.running ? 0 : 1);
        }

        if (state.emu.bios_loaded() && state.emu.running) {
            const int speed_index = std::min(std::max(state.settings.speed_index, 0), 4);
            const double speed = kSpeedMultipliers[speed_index];
            if (state.settings.limit_fps) {
                accumulator += dt * speed;
                if (accumulator > 0.25) {
                    accumulator = 0.25;
                }
                int catchup = 0;
                while (accumulator >= kFrameDuration && catchup < 3) {
                    state.emu.frame();
                    if (frames_since_update >= state.settings.frame_skip) {
                        update_emu_texture(state);
                        frames_since_update = 0;
                    } else {
                        ++frames_since_update;
                    }
                    accumulator -= kFrameDuration;
                    ++catchup;
                }
                if (accumulator < kFrameDuration) {
                    SDL_Delay(1);
                }
            } else {
                state.emu.frame();
                if (frames_since_update >= state.settings.frame_skip) {
                    update_emu_texture(state);
                    frames_since_update = 0;
                } else {
                    ++frames_since_update;
                }
            }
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
    }

    if (audio_dev != 0) {
        SDL_CloseAudioDevice(audio_dev);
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
