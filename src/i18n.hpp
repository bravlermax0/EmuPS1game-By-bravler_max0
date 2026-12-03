#pragma once

#include <string>
#include <utility>
#include <vector>

namespace emups1 {

// Returns the translation for the current UI language.
// Falls back to English, then to the key itself.
const char* tr(const char* key);

// Applies the language setting: "auto" detects the system locale.
void set_language(const std::string& language);
std::string current_language();
std::string system_language();

// Stable language codes with display names, e.g. {"en", "English"}.
const std::vector<std::pair<std::string, const char*>>& available_languages();

}  // namespace emups1
