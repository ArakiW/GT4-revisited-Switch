#pragma once

// Extra-menu UI localization for GT4 Revisited (English, Simplified Chinese, Traditional Chinese, Japanese).
// Persisted in config.ini under [game] language = en | zh_cn | zh_tw | ja.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace gt4r {

enum class UiLang : std::uint8_t {
    En = 0,
    ZhCn = 1,
    ZhTw = 2,
    Ja = 3,
    Count = 4,
};

UiLang ui_lang();
void set_ui_lang(UiLang lang);
UiLang parse_ui_lang(std::string_view s);
const char* ui_lang_code(UiLang lang);
const char* ui_lang_label(UiLang lang);
UiLang detect_system_ui_lang();

inline const char* tr(const char* en, const char* sc, const char* tc, const char* ja) {
    switch (ui_lang()) {
    case UiLang::ZhCn: return sc;
    case UiLang::ZhTw: return tc;
    case UiLang::Ja: return ja;
    default: return en;
    }
}

inline std::string tr_count(size_t n, const char* en1, const char* enN, const char* sc, const char* tc, const char* ja) {
    switch (ui_lang()) {
    case UiLang::ZhCn: return std::to_string(n) + " " + sc;
    case UiLang::ZhTw: return std::to_string(n) + " " + tc;
    case UiLang::Ja: return std::to_string(n) + " " + ja;
    default: return std::to_string(n) + " " + (n == 1 ? en1 : enN);
    }
}

} // namespace gt4r
