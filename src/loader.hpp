#pragma once

#include <string>

namespace emups1 {

struct GameInfo {
    std::string path;
    std::string name;
    std::string format;
    bool valid = false;
};

// Opens a native "open file" dialog and returns the chosen path,
// or an empty string if cancelled / unavailable.
std::string open_file_dialog(const std::string& title, const std::string& filter);

// Detects the game format from the file extension.
GameInfo detect_game(const std::string& path);

}  // namespace emups1
