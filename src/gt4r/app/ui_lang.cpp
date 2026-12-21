#include "gt4r/app/ui_lang.h"

#include "app/ui.h"
#include "base/config.h"

#if defined(__SWITCH__)
#include <switch.h>
#endif

namespace gt4r {

namespace {
UiLang g_ui_lang = UiLang::En;
} // namespace

UiLang ui_lang() { return g_ui_lang; }

void set_ui_lang(UiLang lang) {
    if (static_cast<std::uint8_t>(lang) < static_cast<std::uint8_t>(UiLang::Count)) {
        g_ui_lang = lang;
        gt3r::set_ui_lang(static_cast<int>(g_ui_lang));
    }
}

UiLang parse_ui_lang(std::string_view s) {
    const std::string t = gt3r::to_lower(gt3r::trim(s));
    if (t == "zh_cn" || t == "zh-cn" || t == "zh-hans" || t == "sc" || t == "cn") return UiLang::ZhCn;
    if (t == "zh_tw" || t == "zh-tw" || t == "zh-hant" || t == "tc" || t == "tw" || t == "hk") return UiLang::ZhTw;
    if (t == "ja" || t == "jp" || t == "ja_jp" || t == "ja-jp") return UiLang::Ja;
    return UiLang::En;
}

const char* ui_lang_code(UiLang lang) {
    switch (lang) {
    case UiLang::ZhCn: return "zh_cn";
    case UiLang::ZhTw: return "zh_tw";
    case UiLang::Ja: return "ja";
    default: return "en";
    }
}

const char* ui_lang_label(UiLang lang) {
    switch (lang) {
    case UiLang::ZhCn: return "简体中文";
    case UiLang::ZhTw: return "繁體中文";
    case UiLang::Ja: return "日本語";
    default: return "English";
    }
}

UiLang detect_system_ui_lang() {
#if defined(__SWITCH__)
    if (R_SUCCEEDED(setInitialize())) {
        u64 code = 0;
        SetLanguage lang = SetLanguage_ENUS;
        if (R_SUCCEEDED(setGetSystemLanguage(&code)) && R_SUCCEEDED(setMakeLanguage(code, &lang))) {
            setExit();
            switch (lang) {
            case SetLanguage_ZHCN:
            case SetLanguage_ZHHANS: return UiLang::ZhCn;
            case SetLanguage_ZHTW:
            case SetLanguage_ZHHANT: return UiLang::ZhTw;
            case SetLanguage_JA: return UiLang::Ja;
            default: return UiLang::En;
            }
        }
        setExit();
    }
#endif
    return UiLang::En;
}

} // namespace gt4r
