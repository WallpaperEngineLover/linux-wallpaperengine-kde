#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace WallpaperEngine::Editor {
// The editor's own texts are English, and most of them are the original's: the install's `locale/ui_<code>.json` files
// hold the same strings under keys, so an English text is looked up in `ui_en-us.json` and its key in the chosen
// language. A text that is not one of the original's, or that more than one key holds with different translations,
// stays as it is.
class Translator {
public:
    static std::vector<std::string> languages (const std::filesystem::path& localeFolder);
    static std::string nameOf (const std::string& code);
    // right to left scripts (Arabic, Persian, Hebrew)
    static bool rightToLeft (const std::string& code);

    bool load (const std::filesystem::path& localeFolder, const std::string& code);
    void load (const nlohmann::json& english, const nlohmann::json& target);

    [[nodiscard]] bool active () const { return !m_texts.empty (); }
    // the translation of a label: leading and trailing blanks, a trailing `...` or `:` and a `&` mnemonic do not matter
    [[nodiscard]] std::string translate (const std::string& text) const;
    [[nodiscard]] size_t size () const { return m_texts.size (); }

private:
    [[nodiscard]] std::string lookup (const std::string& text) const;

    std::map<std::string, std::string> m_texts;
};
}
