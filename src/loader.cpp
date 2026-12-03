#include "loader.hpp"

#include <algorithm>
#include <cctype>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#else
#include <cstdio>
#endif

namespace emups1 {

std::string open_file_dialog(const std::string& title, const std::string& filter) {
    (void)filter;
#ifdef _WIN32
    OPENFILENAMEA ofn{};
    char file[MAX_PATH] = "";
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = GetActiveWindow();
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = title.c_str();
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameA(&ofn)) {
        return std::string(file);
    }
    return std::string();
#else
    const char* cmds[][2] = {
        {"zenity", "--file-selection --title=%s"},
        {"kdialog", "--getopenfilename . --title %s"},
    };
    for (const auto& cmd : cmds) {
        std::string pattern = cmd[1];
        const auto pos = pattern.find("%s");
        if (pos != std::string::npos) {
            pattern.replace(pos, 2, "\"" + title + "\"");
        }
        const std::string shell_cmd = std::string(cmd[0]) + " " + pattern + " 2>/dev/null";
        FILE* pipe = popen(shell_cmd.c_str(), "r");
        if (pipe == nullptr) {
            continue;
        }
        char out[1024] = "";
        std::string result;
        if (std::fgets(out, sizeof(out), pipe) != nullptr) {
            result = out;
        }
        pclose(pipe);
        while (!result.empty() && (result.back() == '\n' || result.back() == '\r')) {
            result.pop_back();
        }
        if (!result.empty()) {
            return result;
        }
    }
    return std::string();
#endif
}

GameInfo detect_game(const std::string& path) {
    GameInfo info;
    info.path = path;
    const auto slash = path.find_last_of("/\\");
    info.name = slash == std::string::npos ? path : path.substr(slash + 1);
    const auto dot = info.name.find_last_of('.');
    std::string ext = dot == std::string::npos ? std::string() : info.name.substr(dot + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext == "cue" || ext == "bin" || ext == "iso" || ext == "chd") {
        info.format = ext;
        info.valid = true;
        if (dot != std::string::npos) {
            info.name = info.name.substr(0, dot);
        }
    }
    return info;
}

}  // namespace emups1
