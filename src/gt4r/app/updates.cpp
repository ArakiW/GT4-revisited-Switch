#include "gt4r/app/updates.h"

#include "gt4r/app/app.h"
#include "gt4r/app/online.h"
#include "gt4r/app/ui_lang.h"

#include "base/log.h"
#include "base/config.h"
#include "net/session.h"

#include <algorithm>
#include <cmath>
#include <ctime>

namespace gt4r {

namespace {

namespace rv = gt3r::net;
using Prompt = gt3r::net::UpdatePrompt;

std::string utc_now() {
    char t[32];
    const std::time_t now = std::time(nullptr);
    std::strftime(t, sizeof t, "%Y-%m-%d %H:%M UTC", std::gmtime(&now));
    return t;
}

net::GameVersion read_version(const gt3r::IniDocument& cfg, const char* key) {
    std::optional<net::GameVersion> v = rv::parse_game_version(cfg.get("online", key).value_or(""));
    if (!v) return {};
    v->suffix.clear(); // releases only
    return *v;
}

bool web_url(const std::string& u) { return u.rfind("https://", 0) == 0 || u.rfind("http://", 0) == 0; }

const net::GameVersion& ours() { return net::this_version(); }

} // namespace

Updates& updates() {
    static Updates u;
    return u;
}

bool Updates::enabled(App& app) { return gt3r::to_lower(app.config().get("online", "update_check").value_or("on")) != "off"; }

void Updates::set_enabled(App& app, bool on) {
    app.config().set("online", "update_check", on ? "on" : "off");
    app.save_config();
}

std::string Updates::server(App& app) {
    const std::string s = online_server(app.config());
    return s.empty() ? std::string(kOfferedServer) : s;
}

void Updates::startup(App& app, bool network) {
    const gt3r::IniDocument& cfg = app.config();
    latest_ = read_version(cfg, "update_latest");
    min_online_ = read_version(cfg, "update_min_online");
    dismissed_ = read_version(cfg, "update_dismissed");
    url_ = cfg.get("online", "update_url").value_or("");
    if (!web_url(url_)) url_.clear();
    checked_ = cfg.get("online", "update_checked").value_or("");
    update_due(); // the answer kept may already call for the prompt
    // The online races' server is asked at startup (none when the player chose none).
    const std::string chosen = online_server(cfg);
    if (network && enabled(app) && !chosen.empty()) start(app, chosen);
}

void Updates::check_now(App& app) { start(app, server(app)); }

void Updates::start(App& app, const std::string& server) {
    (void)app;
    state_ = State::Checking;
    error_.clear();
    check_.start(server, ours(), rv::this_platform());
}

void Updates::poll(App& app) {
    std::optional<net::VersionCheck::Result> r = check_.take();
    if (!r) return;
    if (!r->answered) {
        state_ = State::Failed;
        error_ = r->error;
        LOG_INFO("Update check: %s", error_.c_str());
        return;
    }
    set_answer(app, r->answer);
    LOG_INFO("Update check: this is %s; latest %s, online play needs %s%s", ours().to_string().c_str(), latest_.known() ? latest_.number().c_str() : "(none)",
             min_online_.known() ? min_online_.number().c_str() : "any", required() ? " (update required)" : available() ? " (update available)" : "");
}

void Updates::set_answer(App& app, const net::VersionAnswer& a) {
    state_ = State::Done;
    latest_ = a.latest, latest_.suffix.clear();
    min_online_ = a.min_online, min_online_.suffix.clear();
    url_ = web_url(a.url) ? a.url : std::string();
    checked_ = utc_now();
    store(app);
    update_due();
}

void Updates::note_required(App& app, const rv::UpdateRequired& u) {
    if (u.latest.known()) latest_ = u.latest, latest_.suffix.clear();
    if (web_url(u.url)) url_ = u.url;
    if (rv::meets_minimum(ours(), min_online_)) { // (it does not say which version it needs: at least the next patch)
        net::GameVersion next = ours();
        next.suffix.clear();
        ++next.patch;
        min_online_ = u.latest.known() && rv::compare_core(u.latest, next) > 0 ? latest_ : next;
    }
    checked_ = utc_now();
    store(app);
}

// The startup prompt: once per release (not after Later for it, not twice in one run).
void Updates::update_due() {
    const net::GameVersion v = rv::prompt_version(latest_, min_online_);
    startup_due_ = prompt() != Prompt::None && rv::show_startup_prompt(ours(), latest_, min_online_, dismissed_) &&
                   (!shown_.known() || rv::compare_core(v, shown_) > 0);
}

void Updates::store(App& app) {
    gt3r::IniDocument& cfg = app.config();
    cfg.set("online", "update_latest", latest_.known() ? latest_.number() : "");
    cfg.set("online", "update_min_online", min_online_.known() ? min_online_.number() : "");
    cfg.set("online", "update_url", url_);
    cfg.set("online", "update_checked", checked_);
    app.save_config();
}

bool Updates::available() const { return rv::update_available(ours(), latest_); }
bool Updates::required() const { return !rv::meets_minimum(ours(), min_online_); }
// Started by a launcher that installs the releases: only online play's minimum is told (the launcher brings the update).
Prompt Updates::prompt() const {
    const Prompt p = rv::update_prompt(ours(), latest_, min_online_);
    return started_by_launcher() && p != Prompt::Required ? Prompt::None : p;
}
gt3r::net::UpdateLinks Updates::links() const { return rv::update_links(url_, net::this_release_asset()); }

std::string Updates::status_text() const {
    switch (state_) {
    case State::Checking: return tr("checking...", "正在检查...", "正在檢查...", "確認中...");
    case State::Failed: return std::string(tr("could not check (", "检查失败（", "檢查失敗（", "確認失敗（")) + error_ + tr(")", "）", "）", "）");
    default: break;
    }
    if (!known()) return checked_.empty() ? tr("not checked yet", "尚未检查", "尚未檢查", "未確認") : tr("no release announced", "暂无新版本发布", "暫無新版本發佈", "リリース情報なし");
    if (required()) return std::string(tr("update required to play online: version ", "联机需更新至版本 ", "連線需更新至版本 ", "オンラインには更新が必要：")) + latest_.number();
    if (started_by_launcher()) return tr("up to date for online play", "已满足联机版本要求", "已符合連線版本需求", "オンライン対応済み");
    if (available()) return std::string(tr("version ", "新版本 ", "新版本 ", "バージョン ")) + latest_.number() + tr(" is available", " 可用", " 可用", " が利用可能");
    return tr("up to date", "已是最新", "已是最新", "最新です");
}

namespace {

bool open_url(const std::string& url) {
    if (url.empty()) return false;
    if (!SDL_OpenURL(url.c_str())) {
        LOG_WARN("Could not open %s: %s", url.c_str(), SDL_GetError());
        return false;
    }
    LOG_INFO("Opened %s", url.c_str());
    return true;
}

bool scripted_run = false; // (set by App each frame: a scripted run opens no browser)

} // namespace

bool open_web_page(const std::string& url) {
    if (!scripted_run) return open_url(url);
    LOG_INFO("Scripted run: not opening %s", url.c_str());
    return true;
}

bool Updates::open_download() const { return open_web_page(links().download); }

bool Updates::open_notes() const { return open_web_page(links().notes); }

// --- the dialog ---

void Updates::open_dialog() {
    const Prompt kind = prompt();
    if (kind == Prompt::None) return;
    if (!dialog_.open) dialog_.focus = 0; // Download update
    dialog_.open = true;
    dialog_.kind = kind;
    shown_ = rv::prompt_version(latest_, min_online_);
    startup_due_ = false;
}

void Updates::frame(App& app, bool screen_allows) {
    scripted_run = app.scripted();
    if (startup_due_ && screen_allows && !modal() && app.frame() >= 2) { // (over a screen that has run: its page drawn behind)
        LOG_INFO("Update dialog: %s (frame %d)", prompt() == Prompt::Required ? "update required" : "update available", app.frame());
        open_dialog();
    }
}

void Updates::close_dialog(App& app, bool later) {
    if (later) { // not again at startup until a newer release
        dismissed_ = rv::prompt_version(latest_, min_online_);
        app.config().set("online", "update_dismissed", dismissed_.known() ? dismissed_.number() : "");
        app.save_config();
    }
    dialog_.open = false;
    dialog_.wait_release = true;
}

void Updates::activate(App& app, int item) {
    if (started_by_launcher()) return close_dialog(app, true); // (OK: its only button)
    switch (item) {
    case 0: open_download(), close_dialog(app, false); break; // Download update
    case 1: close_dialog(app, true); break;                     // Later
    case 2: open_notes(); break;                                // Release notes (the dialog stays)
    default: break;
    }
}

void Updates::dialog_update(App& app) {
    const gt3r::MenuInput& m = app.menu();
    if (!dialog_.open) { // closed: until its button is let go
        bool held = false;
        for (PadButton b : {PadButton::Cross, PadButton::Circle, PadButton::Triangle, PadButton::Square, PadButton::Start}) held = held || m.held(b);
        if (!held) dialog_.wait_release = false;
        return;
    }
    const gt3r::net::UpdateLinks l = links();
    const bool launcher = started_by_launcher(); // (OK alone)
    const bool notes = !launcher && !l.notes.empty() && l.notes != l.download;
    for (const gt3r::PointerInput::Action& a : app.pointer()) {
        int hit = -1;
        for (int i = 0; i < 3; ++i)
            if (dialog_.items[i].w > 0 && dialog_.items[i].contains(a.x, a.y)) hit = i;
        if (hit < 0) continue;
        if (a.kind == gt3r::PointerInput::Action::Kind::Hover) dialog_.focus = hit;
        else if (a.kind == gt3r::PointerInput::Action::Kind::Click) {
            dialog_.focus = hit;
            return activate(app, hit);
        }
    }
    if (const int h = m.horizontal(); h && dialog_.focus < 2 && !launcher) dialog_.focus = h > 0 ? 1 : 0;
    if (const int v = m.vertical()) dialog_.focus = v > 0 && notes ? 2 : v < 0 && dialog_.focus == 2 ? 0 : dialog_.focus;
    if (m.pressed(PadButton::Cross) || m.pressed(PadButton::Start)) activate(app, dialog_.focus);
    else if (m.pressed(PadButton::Circle) || m.pressed(PadButton::Triangle)) activate(app, 1);
}

void Updates::dialog_render(Ui& ui) {
    for (gt3r::UiRect& r : dialog_.items) r = {};
    if (!dialog_.open) return;
    const bool req = dialog_.kind == Prompt::Required;
    const std::string mine = ours().to_string();
    const std::string title = req ? tr("Update required to play online", "联机需要更新版本", "連線需要更新版本", "オンラインには更新が必要です")
                                  : tr("Update available", "发现新版本", "發現新版本", "アップデートがあります");
    const net::GameVersion need = min_online_.known() ? min_online_ : latest_;
    const std::string body =
        req ? (ui_lang() == UiLang::ZhCn ? "联机游玩需要 GT4 Revisited " + need.number() + " 或更新版本。当前版本为 " + mine + "。离线游玩不受影响。"
               : ui_lang() == UiLang::ZhTw ? "連線遊玩需要 GT4 Revisited " + need.number() + " 或更新版本。目前版本為 " + mine + "。離線遊玩不受影響。"
               : ui_lang() == UiLang::Ja ? "オンライン対戦には GT4 Revisited " + need.number() + " 以降が必要です（現在 " + mine + "）。オフラインには影響しません。"
                                         : "Online play needs GT4 Revisited " + need.number() + " or newer. You have " + mine + ". Offline play is not affected.")
            : (ui_lang() == UiLang::ZhCn ? "GT4 Revisited " + latest_.number() + " 已发布。当前版本为 " + mine + "。"
               : ui_lang() == UiLang::ZhTw ? "GT4 Revisited " + latest_.number() + " 已發佈。目前版本為 " + mine + "。"
               : ui_lang() == UiLang::Ja ? "GT4 Revisited " + latest_.number() + " が利用可能です（現在 " + mine + "）。"
                                         : "GT4 Revisited " + latest_.number() + " is available. You have " + mine + ".");
    const gt3r::net::UpdateLinks l = links();
    const bool launcher = started_by_launcher(); // (a launcher installs the releases: OK alone)
    const bool notes = !launcher && !l.notes.empty() && l.notes != l.download;

    ui.fill(0, 0, ui.width(), ui.height(), Color{0, 0, 0, 160}); // modal: the screen behind dims
    const float w = std::floor(std::min(ui.width() - 32, 340.0f));
    const float pad = 14, bh = 24, lh = 16;
    const std::vector<std::string> lines = Ui::wrap(body, w - 2 * pad);
    const float h = pad + 2 * Ui::kTitleCap + 12 + 11 * float(lines.size()) + 12 + bh + (notes ? 8 + lh : 0) + pad;
    const float x = std::floor((ui.width() - w) / 2), y = std::floor((ui.height() - h) / 2);
    ui.fill_round(x, y, w, h, 6, colors::kPanel);
    ui.frame_round(x, y, w, h, 6, 1, req ? colors::kBad : colors::kOutline);
    float ty = y + pad;
    ui.text_big(x + pad, ty, title, 2, req ? colors::kBad : colors::kAccent);
    ty += 2 * Ui::kTitleCap + 12;
    for (const std::string& line : lines) {
        ui.text(x + pad, ty, line, colors::kText);
        ty += 11;
    }
    ty += 12 - 11 + Ui::kChar;
    if (launcher) {
        dialog_.items[0] = {x + pad, ty, w - 2 * pad, bh};
        ui.button(dialog_.items[0], tr("OK", "确定", "確定", "OK"), true, false, true);
        return;
    }
    const float bw = std::floor((w - 2 * pad - 8) / 2);
    dialog_.items[0] = {x + pad, ty, bw, bh};
    dialog_.items[1] = {x + pad + bw + 8, ty, bw, bh};
    ui.button(dialog_.items[0], tr("Download update", "下载更新", "下載更新", "更新をダウンロード"), dialog_.focus == 0, false, true);
    ui.button(dialog_.items[1], tr("Later", "稍后", "稍後", "あとで"), dialog_.focus == 1, false);
    if (notes) {
        const char* label = tr("Release notes", "更新说明", "更新說明", "リリースノート");
        const float tw = Ui::text_width(label) + 16;
        dialog_.items[2] = {std::floor(x + (w - tw) / 2), ty + bh + 8, tw, lh};
        const gt3r::UiRect& r = dialog_.items[2];
        const bool f = dialog_.focus == 2;
        if (f) ui.fill_round(r.x, r.y, r.w, r.h, 4, colors::kHighlight);
        const float cy = std::floor(r.y + (r.h - Ui::kChar) / 2);
        ui.text_center_in(r.x, r.w, cy, label, f ? colors::kAccent : colors::kDim);
        ui.fill(r.x + 8, cy + Ui::kChar + 2, r.w - 16, 1, f ? colors::kAccent : colors::kDim); // a link
    }
}

std::string Updates::badge_text() const {
    switch (prompt()) {
    case Prompt::Required: return tr("Update required for online", "联机需要更新", "連線需要更新", "オンライン要更新");
    case Prompt::Available: return tr("Update available", "有可用更新", "有可用更新", "更新あり");
    default: return "";
    }
}

} // namespace gt4r
