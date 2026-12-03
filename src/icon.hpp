#pragma once

struct SDL_Window;
struct SDL_Surface;

namespace emups1 {

// Generates the application icon at runtime and assigns it to the window.
void apply_window_icon(SDL_Window* window);

}  // namespace emups1
