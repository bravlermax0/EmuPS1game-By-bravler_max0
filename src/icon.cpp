#include "icon.hpp"

#include <SDL.h>

#include <cmath>

namespace emups1 {
namespace {

SDL_Surface* make_icon(int size) {
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, size, size, 32, SDL_PIXELFORMAT_RGBA32);
    if (surface == nullptr) {
        return nullptr;
    }
    Uint32* pixels = static_cast<Uint32*>(surface->pixels);
    const float half = size * 0.5f;
    const float radius = half - 1.0f;
    const float disc_r = size * 0.30f;
    const float hole_r = size * 0.09f;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float dx = x + 0.5f - half;
            const float dy = y + 0.5f - half;
            const float dist = std::sqrt(dx * dx + dy * dy);
            Uint32 color = 0;
            if (dist <= radius) {
                const float shade = 40.0f + 30.0f * (1.0f - dist / radius);
                color = SDL_MapRGBA(surface->format,
                                    static_cast<Uint8>(shade * 0.8f),
                                    static_cast<Uint8>(shade * 0.6f),
                                    static_cast<Uint8>(shade + 90.0f), 255);
                if (dist <= disc_r) {
                    const Uint8 bright = dist <= hole_r ? 200 : 235;
                    color = SDL_MapRGBA(surface->format, bright, bright, bright, 255);
                }
            }
            pixels[y * size + x] = color;
        }
    }
    return surface;
}

}  // namespace

void apply_window_icon(SDL_Window* window) {
    SDL_Surface* icon = make_icon(32);
    if (icon != nullptr) {
        SDL_SetWindowIcon(window, icon);
        SDL_FreeSurface(icon);
    }
}

}  // namespace emups1
