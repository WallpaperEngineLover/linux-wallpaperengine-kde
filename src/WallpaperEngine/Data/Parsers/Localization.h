#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>

#include "WallpaperEngine/Data/JSON.h"

namespace WallpaperEngine::Data::Parsers {
using JSON = WallpaperEngine::Data::JSON::JSON;

class Localization {
public:
    explicit Localization (const std::optional<JSON>& general, std::string locale = systemLocale ());

    [[nodiscard]] std::string resolve (const std::string& text) const;

    [[nodiscard]] static std::string clean (const std::string& text);

    [[nodiscard]] static std::string systemLocale ();

    /** one of WE's 36 language codes from the system's locale: exact code, else first of the language, else en-us */
    [[nodiscard]] static std::string interfaceLanguage ();

    /** where WE's own interface strings are (the install's locale folder, ui_<language>.json): a "ui_..." key no
     * project table has resolves to WE's text, read on first use */
    static void setInterfaceStrings (std::filesystem::path localeDirectory);

private:
    using Table = std::map<std::string, std::string>;

    [[nodiscard]] static const std::string* interfaceString (const std::string& key);

    std::map<std::string, Table> m_tables;
    const Table* m_preferred = nullptr;
    const Table* m_english = nullptr;
};
}
