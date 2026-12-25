// The home screen's Save editor (docs/SAVE_EDITOR.md): a saved game chosen, then its pages (Career, Garage, Licenses, Events,
// Missions, Prizes, Records, Arcade), each a list as the Controls page's. The changes are made on a copy
// (menu/save_editor.h) and stay there until Save writes them (save/save_edit.h: a backup of the files first, the write read
// back). Pad, keyboard and mouse: up and down choose, left and right change, Cross opens or sets, L1 and R1 turn the page,
// Triangle goes back, Start saves.
//
// GT4R_SAVE_EDITOR="open=<path>", for scripted runs: that save opened at once (a card image, a save's folder).

#include "gt4r/app/app.h"
#include "gt4r/app/car_icon.h"
#include "gt4r/app/editor_popups.h"
#include "gt4r/app/page.h"
#include "gt4r/app/ui_lang.h"
#include "gt4r/menu/save_editor.h"
#include "gt4r/menu/save_editor_prologue.h"
#include "gt4r/save/card_image.h"
#include "gt4r/save/save_edit.h"
#include "gt4r/save/save_library.h"

#include "formats/tex1.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>

namespace gt4r {

namespace {

using gt3r::HitList;
using gt3r::PointerInput;
using gt3r::UiRect;
using menu::GameState;
using menu::SaveEditor;

constexpr float kRowH = 17;
constexpr int kShown = 16;
constexpr float kListX = 20, kListW = 400, kListY = 46;

std::string with_commas(s64 v) {
    std::string s = std::to_string(v < 0 ? -v : v);
    for (int i = int(s.size()) - 3; i > 0; i -= 3) s.insert(size_t(i), ",");
    return v < 0 ? "-" + s : s;
}
std::string credits(s64 v) { return with_commas(v) + " Cr."; }
std::string percent(int v) { return std::to_string(v) + " %"; }
std::string times(int n, const char* one, const char* many, const char* sc = nullptr, const char* tc = nullptr, const char* ja = nullptr) {
    if (sc && tc && ja) {
        switch (ui_lang()) {
        case UiLang::ZhCn: return with_commas(n) + " " + sc;
        case UiLang::ZhTw: return with_commas(n) + " " + tc;
        case UiLang::Ja: return with_commas(n) + " " + ja;
        default: break;
        }
    }
    return with_commas(n) + " " + (n == 1 ? one : many);
}
std::string ordinal(int place) { // 0 first
    const int n = place + 1;
    switch (ui_lang()) {
    case UiLang::ZhCn: return "第 " + std::to_string(n) + " 名";
    case UiLang::ZhTw: return "第 " + std::to_string(n) + " 名";
    case UiLang::Ja: return std::to_string(n) + "位";
    default: return std::to_string(n) + (n % 100 >= 11 && n % 100 <= 13 ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th");
    }
}
std::string day_text(s64 day) {
    switch (ui_lang()) {
    case UiLang::ZhCn: return "第 " + with_commas(day) + " 天";
    case UiLang::ZhTw: return "第 " + with_commas(day) + " 天";
    case UiLang::Ja: return with_commas(day) + "日目";
    default: return "Day " + with_commas(day);
    }
}
// M'SS.mmm as the game writes it.
std::string time_text(u32 ms) {
    if (ms == menu::kNoTime) return "--'--.---";
    char b[32];
    std::snprintf(b, sizeof b, "%u'%02u.%03u", ms / 60'000, ms / 1'000 % 60, ms % 1'000);
    return b;
}
// A day of the calendar (menu/game_records.cpp's day numbers: the proleptic Gregorian ordinal + 1,721,424).
std::string date_text(int game_day) {
    // Days from 1970-01-01 (the ordinal 719,163).
    s64 z = s64(GameState::kFirstDay) + game_day - 1'721'424 - 719'163 + 719'468;
    const s64 era = (z >= 0 ? z : z - 146'096) / 146'097;
    const unsigned doe = unsigned(z - era * 146'097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153, day = doy - (153 * mp + 2) / 5 + 1, month = mp < 10 ? mp + 3 : mp - 9;
    char b[32];
    std::snprintf(b, sizeof b, "%04d-%02u-%02u", int(s64(yoe) + era * 400 + (month <= 2)), month, day);
    return b;
}

struct Row {
    enum class Kind { Heading, Info, Choice, Number, Link } kind = Kind::Info;
    std::string label, value, hint;
    bool enabled = true, accent = false, swatch = false;
    u8 rgb[3] = {};
    std::function<void(int)> change{};
    std::function<void()> activate{}, square{};
    std::string square_hint{}; // "{Square}: ..."
    const char* cross_hint = nullptr; // what Cross does (nullptr -> default open)
    std::string car{}; // a car shown beside the list (its label)
    bool selectable() const { return kind != Kind::Heading && kind != Kind::Info; }
};

struct Page {
    std::string title;
    std::function<void()> build{};
    int sel = -1, top = 0;
    std::string car{}; // the page's car, shown when the row has none
};

class SaveEditorScreen : public Screen {
public:
    SaveEditorScreen(App& app, std::string card) : app_(app), prologue_(app.disc() && app.disc()->info().game == Game::Prologue) {
        product_ = app.disc() ? app.disc()->info().product : "BASCUS-97328";
        std::string data = app.games_dir();
        while (data.size() > 1 && (data.back() == '/' || data.back() == '\\')) data.pop_back();
        data_dir_ = data;
        if (db::SpecDb* sdb = app.db()) codes_ = save::database_codes(*sdb);
        read_list();
        if (!card.empty()) open_card(card);
        if (const char* env = std::getenv("GT4R_SAVE_EDITOR"))
            if (const std::string e = env; e.rfind("open=", 0) == 0) open_path(e.substr(5));
    }

    // A memory card image or a save's game data file.
    bool takes_dropped_file(const std::string& path) const override {
        std::string name = std::filesystem::path(path).filename().string();
        for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
        auto ends = [&name](const char* e) { return name.size() >= std::strlen(e) && name.compare(name.size() - std::strlen(e), std::string::npos, e) == 0; };
        return ends(".ps2") || ends(".mcd") || ends("gamedata");
    }

    void on_event(App&, const SDL_Event& e) override {
        if (e.type == SDL_EVENT_DROP_FILE && e.drop.data) {
            if (takes_dropped_file(e.drop.data)) dropped_ = e.drop.data;
            return;
        }
        // (A held key repeats in a list to choose from.)
        const bool held = e.type == SDL_EVENT_KEY_DOWN && e.key.repeat && picker_.active && e.key.scancode != SDL_SCANCODE_RETURN && e.key.scancode != SDL_SCANCODE_ESCAPE;
        if (e.type == SDL_EVENT_KEY_DOWN && (!e.key.repeat || held)) {
            // Typed into the field in front; its frames are not also the pad's keys.
            if (pad_.active) pad_.key(e.key), typed_wait_ = 12;
            else if (text_.active) text_.key(e.key), typed_wait_ = 12;
            else if (picker_.active) picker_.key(e.key), typed_wait_ = 12;
        }
    }

    void update(App& app, double) override {
        take_picked();
        if (files_.waiting()) return;
        const MenuInput& m = app.menu();
        // Keys typed into a field are not also the pad's.
        if (typed_wait_ > 0) --typed_wait_;
        pointer(app);
        if (confirm_.active) return confirm_.update(m);
        if (typed_wait_ > 0) return;
        if (pad_.active) return pad_.update(m);
        if (text_.active) return text_.update(m);
        if (picker_.active) return picker_.update(m);
        if (!editing()) return update_list(app, m);
        rebuild();
        if (m.pressed(PadButton::R1)) return turn(1);
        if (m.pressed(PadButton::L1)) return turn(-1);
        if (m.pressed(PadButton::Start)) return save();
        if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) return back();
        Page& p = page();
        if (const int v = m.vertical()) move(p, v);
        if (p.sel < 0 || p.sel >= int(rows_.size())) return;
        Row& r = rows_[size_t(p.sel)];
        if (!r.selectable() || !r.enabled) return;
        if (const int h = m.horizontal()) {
            if (r.change) r.change(h), touch();
        } else if (m.pressed(PadButton::Cross)) activate(r);
        else if (m.pressed(PadButton::Square) && r.square) r.square(), touch();
    }

    void render(App& app, Ui& ui) override {
        (void)app;
        hits_.clear();
        if (!editing()) render_list(ui);
        else render_pages(ui);
        if (picker_.active) {
            picker_.render(ui, hits_);
            if (const std::string& label = picker_.items[size_t(picker_.sel)].picture; !label.empty()) pictures_.draw(app_, label, picker_.picture.x, picker_.picture.y);
        }
        if (pad_.active) pad_.render(ui, hits_);
        if (text_.active) text_.render(ui, hits_);
        if (confirm_.active) confirm_.render(ui, hits_);
    }

private:
    App& app_;
    bool prologue_ = false;
    std::string product_, data_dir_;
    save::Codes codes_;

    enum Hit { kRow = 1, kTab, kBack, kSave, kLess, kMore, kListItem };
    HitList hits_;
    DragScroll drag_;
    int typed_wait_ = 0;
    CarIcon pictures_;
    ChoicePopup picker_;
    NumberPopup pad_;
    TextPopup text_;
    QuestionPopup confirm_;

    void pointer(App& app) {
        for (const PointerInput::Action& a : app.pointer()) {
            const gt3r::HitArea* h = hits_.at(a.x, a.y);
            using K = PointerInput::Action::Kind;
            const bool popup = picker_.active || pad_.active || text_.active || confirm_.active;
            if (a.kind == K::Wheel || a.kind == K::Drag || a.kind == K::DragEnd) {
                // The wheel two rows a step; a drag that started on a list's rows (or the open list's) moves it with the finger.
                int steps = 0;
                if (a.kind == K::Wheel) steps = int(std::lround(a.wheel)) * 2;
                else {
                    const gt3r::HitArea* from = hits_.at(a.sx, a.sy);
                    const bool on_rows = from && (picker_.active ? from->id == kPopupItem : !popup && (from->id == kRow || from->id == kLess || from->id == kMore || from->id == kListItem));
                    steps = drag_.feed(a, on_rows, kRowH);
                    if (!steps) continue;
                    if (!picker_.active && !editing()) steps *= 2; // (the card list moves its selection: half a step a row below)
                }
                if (picker_.active) picker_.wheel(steps);
                else if (!popup && editing()) page().top = std::clamp(page().top - steps, 0, std::max(0, int(rows_.size()) - kShown));
                else if (!popup) list_sel_ = std::clamp(list_sel_ - steps / 2, 0, int(list_.size()) + 1);
                continue;
            }
            // (The right button and the header's "< Back" are the pad's Triangle this frame: App::iterate.)
            if (a.kind == K::Back) continue;
            if (a.kind != K::Hover && a.kind != K::Click) continue;
            const bool click = a.kind == K::Click;
            if (!h) {
                if (click && picker_.active && !app.on_back_button(a.x, a.y)) picker_.close(); // (beside the list)
                continue;
            }
            switch (h->id) {
            case kPopupItem:
                picker_.sel = h->arg;
                if (click) picker_.choose(h->arg);
                break;
            case kPopupKey:
                (pad_.active ? pad_.focus : text_.focus) = h->arg;
                if (click) pad_.active ? pad_.press(h->arg) : text_.press(h->arg);
                break;
            case kPopupAnswer:
                confirm_.focus = h->arg;
                if (click) confirm_.answer(h->arg);
                break;
            case kTab:
                if (click) tab_ = h->arg, open_tab();
                break;
            case kSave:
                if (click) save();
                break;
            case kListItem:
                list_sel_ = h->arg;
                if (click) choose_listed();
                break;
            case kRow:
            case kLess:
            case kMore:
                if (h->arg < 0 || h->arg >= int(rows_.size()) || !rows_[size_t(h->arg)].selectable()) break;
                page().sel = h->arg;
                if (click) {
                    Row& r = rows_[size_t(h->arg)];
                    if (!r.enabled) break;
                    if (h->id != kRow && r.change) {
                        const std::function<void(int)> f = r.change;
                        f(h->id == kMore ? 1 : -1), touch();
                    } else activate(r);
                }
                break;
            default: break;
            }
            if (click) break; // (what was drawn may have changed)
        }
    }

    // ---- The list of saves ---------------------------------------------------------------------------------------------
    struct Listed {
        std::string label, value, card;
        bool readable = true;
    };
    std::vector<Listed> list_;
    int list_sel_ = 0, list_top_ = 0;
    std::string message_; // what went wrong, or what was done
    bool bad_ = false;

    void read_list() {
        list_.clear();
        const save::SaveLibrary library(data_dir_, product_);
        if (codes_.code || prologue_)
            for (const save::SavedGame& g : library.games(codes_)) {
                Listed l;
                l.card = g.card, l.readable = g.readable;
                l.label = g.readable ? (g.name.empty() ? std::string(tr("(no name)", "(无名称)", "(無名稱)", "(名称なし)")) : g.name)
                                     : std::string(tr("(does not read)", "(无法读取)", "(無法讀取)", "(読込不可)"));
                if (g.current) l.label += tr(", the game being played", "（当前存档）", "（目前存檔）", "（プレイ中）");
                if (g.readable && !prologue_) l.value = credits(g.money) + ", " + times(g.cars, "car", "cars", "辆车", "輛車", "台");
                if (g.when) {
                    const std::tm tm = *std::localtime(&g.when);
                    char b[40];
                    std::snprintf(b, sizeof b, "%s%04d-%02d-%02d %02d:%02d", l.value.empty() ? "" : ", ", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
                    l.value += b;
                }
                list_.push_back(std::move(l));
            }
        list_sel_ = std::clamp(list_sel_, 0, int(list_.size()) + 1);
    }

    void update_list(App& app, const MenuInput& m) {
        const int count = int(list_.size()) + 2;
        if (const int v = m.vertical()) list_sel_ = std::clamp(list_sel_ + v, 0, count - 1);
        if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) return app.pop();
        if (m.pressed(PadButton::Cross)) choose_listed();
    }
    void choose_listed() {
        message_.clear(), bad_ = false;
        if (list_sel_ < int(list_.size())) open_card(list_[size_t(list_sel_)].card);
        else if (list_sel_ == int(list_.size())) {
            static const SDL_DialogFileFilter kFilters[] = {{"Memory card images", "ps2;mcd"}, {"All files", "*"}};
            files_.open_file(app_, kFilters, 2);
        } else files_.open_folder(app_);
    }

    void render_list(Ui& ui) {
        page_header(app_, ui, tr("SAVE EDITOR", "存档编辑器", "存檔編輯器", "セーブエディタ"), app_.disc() ? app_.disc()->info().description : std::string());
        const int count = int(list_.size()) + 2;
        list_top_ = std::clamp(list_top_, std::max(0, list_sel_ - kShown + 1), list_sel_);
        for (int i = list_top_; i < std::min(count, list_top_ + kShown); ++i) {
            const float y = 34 + float(i - list_top_) * kRowH;
            const bool on = i == list_sel_, other = i >= int(list_.size());
            ui.fill_round(kListX, y - 3, 600, 15, 3, on ? colors::kHighlight : colors::kPanel);
            ui.text(kListX + 10, y,
                    other ? std::string(i == int(list_.size())
                                            ? tr("Another save: a memory card image (.ps2, .mcd) or a save's game data file",
                                                 "其他存档：记忆卡镜像 (.ps2 / .mcd) 或存档数据文件",
                                                 "其他存檔：記憶卡映像 (.ps2 / .mcd) 或存檔資料檔案",
                                                 "別のセーブ：メモリーカード (.ps2 / .mcd) またはデータファイル")
                                            : tr("Another save: its folder", "其他存档：选择文件夹", "其他存檔：選擇資料夾", "別のセーブ：フォルダを選択"))
                          : Ui::elide(list_[size_t(i)].label, 270),
                    on ? colors::kText : colors::kDim);
            if (!other) ui.text_right(kListX + 592, y, Ui::elide(list_[size_t(i)].value, 310), list_[size_t(i)].readable ? colors::kDim : colors::kBad);
            hits_.add({kListX, y - 3, 600, kRowH}, kListItem, i);
        }
        if (list_.empty()) ui.text(kListX + 10, 34 + kRowH * 2.5f, tr("There is no saved game here yet.", "当前目录暂无存档。", "目前目錄尚無存檔。", "セーブデータはまだありません。"), colors::kDim);
        message(ui);
        ui.footer(tr("{Up/Down}: select  {Cross}: open  {Triangle}: back", "{Up/Down}: 选择  {Cross}: 打开  {Triangle}: 返回", "{Up/Down}: 選擇  {Cross}: 開啟  {Triangle}: 返回", "{Up/Down}: 選択  {Cross}: 開く  {Triangle}: 戻る"));
    }

    void message(Ui& ui) {
        if (message_.empty()) return;
        float y = Ui::kHeight - 29 - 12 * float(Ui::wrap(message_, 600).size() - 1);
        for (const std::string& line : Ui::wrap(message_, 600)) ui.text(kListX, y, line, bad_ ? colors::kBad : colors::kGood), y += 12;
    }
    void fail(std::string text) { message_ = std::move(text), bad_ = true; }
    void done(std::string text) { message_ = std::move(text), bad_ = false; }

    // A path from the system's window or a file dropped on ours.
    FileWindow files_;
    std::string dropped_;
    void take_picked() {
        std::string path, error;
        if (files_.take(path, error) && !error.empty()) return fail(error);
        if (path.empty()) path.swap(dropped_);
        if (path.empty()) return;
        dropped_.clear();
        if (editing() && edited_) return fail(tr("Save or leave this save first.", "请先保存或退出当前存档。", "請先儲存或離開目前存檔。", "先に現在のセーブを保存または閉じてください。"));
        close();
        open_path(path);
    }

    // ---- A save open ---------------------------------------------------------------------------------------------------
    std::optional<save::SaveDocument> document_;
    std::unique_ptr<SaveEditor> editor_;
    std::unique_ptr<menu::PrologueSaveEditor> prologue_editor_;
    bool edited_ = false;
    std::string title_;

    bool editing() const { return document_.has_value(); }
    GameState& state() { return editor_->state(); }

    void open_card(const std::string& card) {
        const std::filesystem::path folder = std::filesystem::path(card) / save::game_folder_name(product_);
        open_place({save::EditPlace::Kind::Folder, folder.string()}, card);
    }
    void open_path(const std::string& path) {
        std::string why;
        const std::optional<save::EditPlace> place = save::edit_place(path, product_, &why);
        if (!place) return fail(why);
        open_place(*place, "");
    }
    void open_place(const save::EditPlace& place, const std::string& card) {
        std::string why;
        std::optional<save::SaveDocument> d = save::SaveDocument::open(place, codes_, product_, &why);
        if (!d) return fail(why);
        try {
            menu::RuntimeConfig config;
            gt3r::Vfs* vfs = app_.vfs();
            config.list = [vfs](const std::string& folder) { return vfs->list_dir(folder); };
            if (Disc* disc = app_.disc()) config.program_image = [disc] { return disc->program_image(); };
            if (Disc* disc = app_.disc()) config.region = disc->info().region, config.product = disc->info().product;
            if (const std::vector<std::string> languages = menu::project_languages(config.list, prologue_ ? "prologue" : "boot"); !languages.empty()) {
                config.language = languages[0];
                if (Disc* disc = app_.disc(); disc && std::find(languages.begin(), languages.end(), disc->info().language) != languages.end())
                    config.language = disc->info().language;
            }
            auto read = [vfs](const std::string& path) { return vfs->read(path); };
            if (prologue_) {
                prologue_editor_ = std::make_unique<menu::PrologueSaveEditor>(read, config);
                prologue_editor_->start(d->state);
            } else {
                if (!editor_) editor_ = std::make_unique<SaveEditor>(read, config);
                editor_->start(d->state);
            }
        } catch (const std::exception& e) {
            editor_.reset(), prologue_editor_.reset();
            return fail(std::string(tr("The save could not be opened with this disc: ", "当前光盘无法打开此存档：", "目前光碟無法開啟此存檔：", "このディスクではセーブを開けませんでした：")) + e.what());
        }
        document_ = std::move(d);
        title_ = place.kind == save::EditPlace::Kind::Image ? std::filesystem::path(place.path).filename().string()
                                                            : card.empty() ? place.path : std::string(tr("Saved game", "游戏存档", "遊戲存檔", "セーブデータ"));
        edited_ = false, message_.clear();
        tab_ = 0, stack_.clear(), open_tab(), dirty_ = true;
    }
    void close() {
        document_.reset(), stack_.clear(), rows_.clear(), edited_ = false;
        read_list();
    }

    void take_state() { document_->state = prologue_ ? prologue_editor_->state() : editor_->state(); }

    void save() {
        take_state();
        if (!document_->changed()) {
            edited_ = false;
            return done(tr("There is nothing to save: no change was made.", "未作任何修改，无需保存。", "未作任何修改，無需儲存。", "変更がないため保存は不要です。"));
        }
        const save::SaveDocument::Written w = document_->write((std::filesystem::path(data_dir_) / "backups").string());
        if (!w.ok) return fail(w.message + (w.backup.empty() ? std::string() : std::string(tr(" The backup is in ", " 备份位于 ", " 備份位於 ", " バックアップ先：")) + w.backup));
        edited_ = false;
        done(std::string(tr("Saved. The save as it was is kept in ", "已保存。原存档已备份至 ", "已儲存。原存檔已備份至 ", "保存しました。元のバックアップ：")) + w.backup);
    }

    void back() {
        message_.clear();
        if (stack_.size() > 1) {
            stack_.pop_back();
            dirty_ = true;
            return;
        }
        take_state();
        if (edited_ && document_->changed()) {
            confirm_.open(tr("This save has changes that are not written.", "此存档有尚未保存的更改。", "此存檔有尚未儲存的變更。", "未保存の変更があります。"),
                          {{tr("Save them", "保存更改", "儲存變更", "保存する"),
                            [this] {
                                save();
                                if (!bad_) close();
                            }},
                           {tr("Leave without saving", "不保存退出", "不儲存離開", "保存せず閉じる"), [this] { close(); }},
                           {tr("Stay", "继续编辑", "繼續編輯", "続ける"), [] {}}});
            return;
        }
        close();
    }

    // ---- Pages ---------------------------------------------------------------------------------------------------------
    std::vector<Page> stack_;
    std::vector<Row> rows_;
    bool dirty_ = true;
    int tab_ = 0;

    std::vector<std::string> tabs() const {
        if (prologue_) return {tr("Career", "生涯", "生涯", "キャリア"), tr("Licenses", "驾照", "駕照", "ライセンス")};
        return {tr("Career", "生涯", "生涯", "キャリア"),
                tr("Garage", "车库", "車庫", "ガレージ"),
                tr("Licenses", "驾照", "駕照", "ライセンス"),
                tr("Events", "赛事", "賽事", "イベント"),
                tr("Missions", "任务", "任務", "ミッション"),
                tr("Prizes", "奖品", "獎品", "プレゼント"),
                tr("Records", "记录", "紀錄", "記録"),
                tr("Arcade", "街机", "街機", "アーケード")};
    }
    Page& page() { return stack_.back(); }
    void push(std::string title, std::function<void()> build) { stack_.push_back({std::move(title), std::move(build)}), dirty_ = true, message_.clear(); }
    void open_tab() {
        stack_.clear();
        message_.clear();
        const std::string name = tabs()[size_t(tab_)];
        std::function<void()> build;
        if (prologue_) build = tab_ == 0 ? std::function<void()>([this] { build_prologue(); }) : [this] { build_prologue_licenses(); };
        else {
            const std::function<void()> all[8] = {[this] { build_career(); }, [this] { build_garage(); }, [this] { build_licenses(); }, [this] { build_events(); },
                                                  [this] { build_missions(); }, [this] { build_prizes(); }, [this] { build_records(); }, [this] { build_arcade(); }};
            build = all[tab_];
        }
        stack_.push_back({name, std::move(build)});
        dirty_ = true;
    }
    void turn(int d) {
        const int n = int(tabs().size());
        tab_ = (tab_ + d + n) % n;
        open_tab();
    }
    void touch() { dirty_ = true; }
    // A change made by a row.
    void changed() { edited_ = true, dirty_ = true, message_.clear(); }

    void rebuild() {
        if (!dirty_) return;
        dirty_ = false;
        rows_.clear();
        Page& p = page();
        try {
            p.build();
        } catch (const std::exception& e) {
            fail(e.what());
        }
        if (p.sel >= int(rows_.size())) p.sel = int(rows_.size()) - 1;
        if (p.sel < 0 || !rows_[size_t(p.sel)].selectable()) {
            int at = std::max(p.sel, 0);
            p.sel = -1;
            for (int i = at; i < int(rows_.size()) && p.sel < 0; ++i)
                if (rows_[size_t(i)].selectable()) p.sel = i;
            for (int i = std::min(at, int(rows_.size()) - 1); i >= 0 && p.sel < 0; --i)
                if (rows_[size_t(i)].selectable()) p.sel = i;
        }
        show(p);
    }
    void show(Page& p) {
        const int n = int(rows_.size());
        if (p.sel >= 0) {
            // (a heading over the row stays in the picture)
            const int above = p.sel > 0 && !rows_[size_t(p.sel - 1)].selectable() ? p.sel - 1 : p.sel;
            if (above < p.top) p.top = above;
            if (p.sel >= p.top + kShown) p.top = p.sel - kShown + 1;
        }
        p.top = std::clamp(p.top, 0, std::max(0, n - kShown));
    }
    void move(Page& p, int v) {
        for (int i = p.sel + v; i >= 0 && i < int(rows_.size()); i += v)
            if (rows_[size_t(i)].selectable()) {
                p.sel = i;
                break;
            }
        if (v < 0 && p.sel >= 0) { // (at the first row: what is over it shows)
            bool first = true;
            for (int i = 0; i < p.sel; ++i) first = first && !rows_[size_t(i)].selectable();
            if (first) p.top = 0;
        }
        show(p);
    }
    void activate(Row& r) {
        if (!r.selectable() || !r.enabled) return;
        if (r.activate) {
            const std::function<void()> f = r.activate; // (the rows may be made again by it)
            f();
        } else if (r.change) {
            const std::function<void(int)> f = r.change;
            f(1);
        }
        touch();
    }

    // Row makers.
    void heading(std::string label) { rows_.push_back({Row::Kind::Heading, std::move(label), {}, {}}); }
    void info(std::string label, std::string value, std::string hint = {}) { rows_.push_back({Row::Kind::Info, std::move(label), std::move(value), std::move(hint)}); }
    Row& link(std::string label, std::string value, std::string hint, std::function<void()> f) {
        Row r{Row::Kind::Link, std::move(label), std::move(value), std::move(hint)};
        r.activate = std::move(f);
        rows_.push_back(std::move(r));
        return rows_.back();
    }
    Row& choice(std::string label, const std::vector<std::string>& options, int now, std::function<void(int)> set, std::string hint = {}) {
        Row r{Row::Kind::Choice, std::move(label), now >= 0 && now < int(options.size()) ? options[size_t(now)] : std::string("-"), std::move(hint)};
        const int n = int(options.size());
        r.change = [this, now, n, set = std::move(set)](int d) {
            const int to = now < 0 ? (d > 0 ? 0 : n - 1) : (now + d + n) % n;
            if (to != now) set(to), changed();
        };
        rows_.push_back(std::move(r));
        return rows_.back();
    }
    Row& number(std::string label, s64 now, s64 lo, s64 hi, s64 step, std::function<void(s64)> set, std::string hint = {}, std::function<std::string(s64)> text = {}) {
        Row r{Row::Kind::Number, label, text ? text(now) : with_commas(now), std::move(hint)};
        auto put = [this, now, lo, hi, set](s64 v) {
            v = std::clamp(v, lo, hi);
            if (v != now) set(v), changed();
        };
        r.change = [put, now, step](int d) { put(d > 0 ? (now / step + 1) * step : (now % step ? now / step : now / step - 1) * step); };
        r.activate = [this, label, now, lo, hi, put] { pad_.open(label, now, lo, hi, false, put); };
        rows_.push_back(std::move(r));
        return rows_.back();
    }

    void render_pages(Ui& ui) {
        rebuild();
        page_header(app_, ui, tr("SAVE EDITOR", "存档编辑器", "存檔編輯器", "セーブエディタ"),
                    title_ + (edited_ ? tr("  (changed, not saved)", "  (已修改，未保存)", "  (已修改，未儲存)", "  (未保存の変更あり)") : ""));
        float x = kListX;
        const std::vector<std::string> names = tabs();
        for (size_t i = 0; i < names.size(); ++i) {
            const float w = ui.tab(x, 23, 15, names[i], int(i) == tab_, false);
            hits_.add({x, 23, w, 15}, kTab, int(i));
            x += w + 4;
        }
        const UiRect save_button{556, 23, 64, 15};
        ui.button(save_button, tr("Save", "保存", "儲存", "保存"), false, false, edited_);
        hits_.add(save_button, kSave);
        Page& p = page();
        const int n = int(rows_.size());
        for (int i = p.top; i < std::min(n, p.top + kShown); ++i) {
            const Row& r = rows_[size_t(i)];
            const float y = kListY + float(i - p.top) * kRowH;
            const bool on = i == p.sel;
            if (r.kind == Row::Kind::Heading) {
                ui.text(kListX + 2, y, Ui::elide(r.label, kListW), colors::kAccent);
                continue;
            }
            if (r.selectable()) {
                ui.fill_round(kListX, y - 3, kListW, 15, 3, on ? colors::kHighlight : colors::kPanel);
                hits_.add({kListX, y - 3, kListW, kRowH}, kRow, i);
            }
            const Color c = !r.enabled ? Color{90, 90, 100} : r.selectable() ? (on ? colors::kText : colors::kDim) : colors::kDim;
            float right = kListX + kListW - 8;
            if (on && r.enabled && r.change) {
                ui.text_right(right, y, ">", colors::kAccent);
                hits_.add({right - 10, y - 3, 18, kRowH}, kMore, i);
                right -= 12;
            } else if (r.kind == Row::Kind::Link && r.enabled) {
                ui.text_right(right, y, ">", on ? colors::kAccent : colors::kDim);
                right -= 12;
            }
            const std::string value = Ui::elide(r.value, 230);
            const float vw = value.empty() ? 0 : Ui::text_width(value);
            ui.text_right(right, y, value, r.accent ? colors::kAccent : c);
            float left = right - vw;
            if (r.swatch) {
                ui.fill_round(left - 18, y - 1, 14, 10, 2, Color{r.rgb[0], r.rgb[1], r.rgb[2]});
                ui.frame_round(left - 18, y - 1, 14, 10, 2, 1, colors::kOutline);
                left -= 18;
            }
            if (on && r.enabled && r.change) {
                ui.text_right(left - 6, y, "<", colors::kAccent);
                hits_.add({left - 18, y - 3, 18, kRowH}, kLess, i);
                left -= 16;
            }
            ui.text(kListX + 10, y, Ui::elide(r.label, std::max(60.0f, left - kListX - 18)), c);
        }
        if (n > kShown) ui.scrollbar({kListX, kListY - 3, kListW + 8, kShown * kRowH}, float(n) * kRowH, float(p.top) * kRowH);
        // Beside the list: what the row is.
        const float px = 440, pw = 180;
        float y = kListY;
        if (stack_.size() > 1) {
            for (const std::string& line : Ui::wrap(page().title, pw)) ui.text(px, y, line, colors::kAccent), y += 12;
            y += 4;
        }
        std::string foot = tr("{Up/Down}: select", "{Up/Down}: 选择", "{Up/Down}: 選擇", "{Up/Down}: 選択");
        if (p.sel >= 0 && p.sel < n) {
            const Row& r = rows_[size_t(p.sel)];
            for (const std::string& line : Ui::wrap(r.hint, pw)) ui.text(px, y, line, colors::kDim), y += 12;
            if (r.enabled) {
                if (r.change) foot += tr("  {Left/Right}: change", "  {Left/Right}: 修改", "  {Left/Right}: 修改", "  {Left/Right}: 変更");
                if (r.activate)
                    foot += std::string("  {Cross}: ") +
                            (r.kind == Row::Kind::Number ? tr("type it", "输入数值", "輸入數值", "数値入力")
                                                         : (r.cross_hint ? r.cross_hint : tr("open", "打开", "開啟", "開く")));
                if (r.square && !r.square_hint.empty()) foot += "  " + r.square_hint;
            }
        }
        if (!picker_.active) {
            const std::string& car = p.sel >= 0 && p.sel < n && !rows_[size_t(p.sel)].car.empty() ? rows_[size_t(p.sel)].car : p.car;
            if (!car.empty()) pictures_.draw(app_, car, px, y + 4);
        }
        if (!prologue_) {
            y = kListY + 12 * kRowH;
            ui.text(px, y, Ui::elide(state().username, pw), colors::kText), y += 14;
            ui.text(px, y, credits(state().money), colors::kDim), y += 12;
            ui.text(px, y, day_text(editor_->days() + 1), colors::kDim), y += 12;
            ui.text(px, y, times(state().garage_count(), "car", "cars", "辆车", "輛車", "台"), colors::kDim);
        }
        message(ui);
        ui.footer(foot + tr("  {L1} {R1}: page  {Start}: save  {Triangle}: back", "  {L1} {R1}: 切换标签  {Start}: 保存  {Triangle}: 返回", "  {L1} {R1}: 切換分頁  {Start}: 儲存  {Triangle}: 返回", "  {L1} {R1}: タブ  {Start}: 保存  {Triangle}: 戻る"));
    }

    // ---- Career --------------------------------------------------------------------------------------------------------
    void build_career() {
        SaveEditor& e = *editor_;
        GameState& s = state();
        link(tr("Name", "玩家名称", "玩家名稱", "名前"), s.username,
             tr("Up to ten letters, as on the game's own name page.", "最多 10 个字符，与游戏内名称输入页面一致。", "最多 10 個字元，與遊戲內名稱輸入頁面一致。", "最大10文字（ゲーム内の名前入力と同様）。"),
             [this] {
                 text_.open(tr("Name", "玩家名称", "玩家名稱", "名前"), state().username, SaveEditor::kNameLetters, [this](const std::string& v) {
                     if (v != state().username) editor_->set_name(v), changed();
                 });
             });
        number(tr("Credits", "金钱", "金錢", "クレジット"), s.money, 0, std::max(SaveEditor::kMaxMoney, s.money), 100'000, [this](s64 v) { editor_->set_money(v); },
               tr("Left and right change it by 100,000.", "按左右键每次增减 100,000 Cr.。", "按左右鍵每次增減 100,000 Cr.。", "左右キーで100,000ずつ増減します。"), credits);
        number(tr("Day", "游戏天数", "遊戲天數", "経過日数"), e.days() + 1, 1, SaveEditor::kMaxDays + 1, 1, [this](s64 v) { editor_->set_days(int(v) - 1); },
               tr("The used car lots and some presents go by it. Going back takes the days after it out of the diary.",
                  "二手车行刷新和部分奖励取决于天数。将天数调小会移除该日之后的日记记录。",
                  "二手車行刷新與部分獎勵取決於天數。將天數調小會移除該日之後的日記紀錄。",
                  "中古車ラインナップや一部特典に影響します。戻すとそれ以降の日記は削除されます。"),
               [](s64 v) { return day_text(v) + ", " + date_text(int(v) - 1); });
        const int done = e.completion();
        info(tr("Complete", "完成度", "完成度", "達成率"), std::to_string(done / 10) + "." + std::to_string(done % 10) + " %");
        info(tr("A-spec points", "A-spec 积分", "A-spec 積分", "A-spec ポイント"), with_commas(e.aspec_points()) + " pts");
        heading(tr("B-spec driver", "B-spec 车手", "B-spec 車手", "B-spec ドライバー"));
        const SaveEditor::BSpec b = e.bspec();
        info(tr("B-spec Skill", "B-spec 技能值", "B-spec 技能值", "B-spec スキル"), with_commas(b.skill));
        info(tr("Machine / Course / Battle Skill", "车辆 / 赛道 / 竞速技能", "車輛 / 賽道 / 競速技能", "マシン / コース / バトル"),
             std::to_string(b.machine) + " / " + std::to_string(b.course) + " / " + std::to_string(b.battle));
        int all = 0;
        for (int k = 0; k < SaveEditor::kCarClasses; ++k) all += e.bspec_class_level(k);
        all /= SaveEditor::kCarClasses;
        auto level = [](s64 v) { return percent(int(v)); };
        number(tr("Experience with every car", "全部车组熟练度", "全部車組熟練度", "全車種クラス経験値"), all, 0, 100, 5,
               [this](s64 v) { for (int k = 0; k < SaveEditor::kCarClasses; ++k) editor_->set_bspec_class_level(k, int(v)); },
               tr("How much the B-spec driver has learned, for all eight classes of cars at once.", "同时设置 B-spec 车手在全部 8 个车辆级别上的熟练度。", "同時設定 B-spec 車手在全部 8 個車輛級別上的熟練度。", "全8クラスのマシン経験値を一括設定します。"),
               level);
        link(tr("Experience by class of car", "按车辆级别设置熟练度", "依車輛級別設定熟練度", "クラス別のマシン経験値"), "",
             tr("Each class of cars by itself.", "分别调整每个车辆级别的熟练度。", "分別調整每個車輛級別的熟練度。", "クラスごとに個別設定します。"),
             [this] {
                 push(tr("Experience by class of car", "按车辆级别设置熟练度", "依車輛級別設定熟練度", "クラス別のマシン経験値"), [this] {
                     for (int k = 0; k < SaveEditor::kCarClasses; ++k) {
                         const std::string suffix = k == 0 ? tr(" (the slowest cars)", "（最慢车型）", "（最慢車型）", "（最遅クラス）")
                                                           : k == 7 ? tr(" (the fastest cars)", "（最快车型）", "（最快車型）", "（最速クラス）")
                                                                    : "";
                         number(std::string(tr("Class ", "级别 ", "級別 ", "クラス ")) + std::to_string(k + 1) + suffix,
                                editor_->bspec_class_level(k), 0, 100, 5,
                                [this, k](s64 v) { editor_->set_bspec_class_level(k, int(v)); }, "", [](s64 v) { return percent(int(v)); });
                     }
                 });
             });
        number(tr("Knowledge of the courses", "赛道熟悉度", "賽道熟悉度", "コース習熟度"), e.bspec_course_level(), 0, 100, 5,
               [this](s64 v) { editor_->set_bspec_course_level(int(v)); },
               tr("Of all the courses the B-spec driver can learn.", "B-spec 车手对所有可学习赛道的熟悉度。", "B-spec 車手對所有可學習賽道的熟悉度。", "B-specドライバーの全コース習熟度。"),
               level);
        heading(tr("Totals", "统计数据", "統計資料", "戦績"));
        number(tr("Total prize credits", "累计奖金", "累計獎金", "獲得賞金合計"), s.total_prize_money, 0, std::max(SaveEditor::kMaxMoney, s.total_prize_money), 100'000,
               [this](s64 v) { state().total_prize_money = v; }, "", credits);
        number(tr("Total prize cars", "累计奖励车数", "累計獎勵車數", "獲得プレゼントカー数"), s.total_prize_cars, 0, SaveEditor::kMaxCount, 1,
               [this](s64 v) { state().total_prize_cars = u32(v); },
               tr("The Status page's count: no car comes with it.", "仅修改状态页显示的数量，不会实际赠送车辆。", "僅修改狀態頁顯示的數量，不會實際贈送車輛。", "ステータス画面の表示数のみ変更（車は追加されません）。"));
        for (int p = 1; p < 7; ++p)
            number(std::string(tr("Races finished ", "完赛次数：", "完賽次數：", "レース結果 ")) + ordinal(p - 1), s.rank_counts[size_t(p)], 0, SaveEditor::kMaxCount, 1,
                   [this, p](s64 v) { editor_->set_finishes(p, u32(v)); },
                   p == 1 ? tr("The wins of the Status page.", "状态页显示的冠军次数。", "狀態頁顯示的冠軍次數。", "ステータス画面の勝利数。") : "");
        number(tr("Races not finished", "未完赛次数", "未完賽次數", "リタイア回数"), s.rank_counts[0], 0, SaveEditor::kMaxCount, 1, [this](s64 v) { editor_->set_finishes(0, u32(v)); });
        const bool miles = std::string(e.distance_unit()) == "miles";
        const s64 unit = miles ? 1'609 : 1'000;
        for (bool aspec : {true, false}) {
            s64& m = aspec ? s.aspec_distance : s.bspec_distance;
            number(aspec ? tr("A-spec mileage", "A-spec 里程", "A-spec 里程", "A-spec 走行距離") : tr("B-spec mileage", "B-spec 里程", "B-spec 里程", "B-spec 走行距離"),
                   m / unit, 0, 9'999'999, 100, [this, aspec, unit](s64 v) { (aspec ? state().aspec_distance : state().bspec_distance) = v * unit; }, "",
                   [miles](s64 v) { return with_commas(v) + (miles ? " miles" : " km"); });
        }
        heading(tr("Also kept in the save", "其他存档标记", "其他存檔標記", "その他のフラグ"));
        choice(tr("Ending movie", "通关片尾动画", "通關片尾動畫", "エンディングムービー"),
               {tr("Not seen yet", "未解锁", "未解鎖", "未解放"), tr("Can be watched", "已解锁可观看", "已解鎖可觀看", "視聴可能")},
               e.ending_seen(), [this](int i) { editor_->set_ending_seen(i == 1); });
        choice(tr("Credits from Gran Turismo 3", "GT3 继承资金", "GT3 繼承資金", "GT3からの資金引き継ぎ"),
               {tr("Can still be brought over", "尚未继承", "尚未繼承", "未引き継ぎ"), tr("Already brought over", "已继承", "已繼承", "引き継ぎ済み")},
               s.withdrawn != 0, [this](int i) { state().withdrawn = i; });
        choice(tr("Licenses from Prologue", "序章驾照继承", "序章駕照繼承", "プロローグからのライセンス引き継ぎ"),
               {tr("Can still be brought over", "尚未继承", "尚未繼承", "未引き継ぎ"), tr("Already brought over", "已继承", "已繼承", "引き継ぎ済み")},
               s.withdrawn_gt4p != 0, [this](int i) { state().withdrawn_gt4p = i; });
        if (const std::string c = e.championship_under_way(); !c.empty())
            link(tr("Championship under way", "进行中的锦标赛", "進行中的錦標賽", "進行中のチャンピオンシップ"), c,
                 tr("Give it up: it starts again from its first race.", "放弃后将需要从第一场比赛重新开始。", "放棄後將需要從第一場比賽重新開始。", "棄権すると第1戦からやり直しになります。"),
                 [this, c] {
                     confirm_.open(std::string(tr("Give up ", "确认放弃 ", "確認放棄 ", "棄権しますか：")) + c + "?",
                                   {{tr("Give it up", "放弃锦标赛", "放棄錦標賽", "棄権する"), [this] { editor_->abandon_championship(), changed(); }},
                                    {tr("Keep it", "保留进度", "保留進度", "続ける"), [] {}}});
                 });
        if (const int sold = e.used_sold())
            link(tr("Used cars sold this week", "本周已售二手车", "本週已售二手車", "今週売却済みの中古車"),
                 times(sold, "car", "cars", "辆", "輛", "台"),
                 tr("Put them back on sale.", "重新上架本周已售出的二手车。", "重新上架本週已售出的二手車。", "売り切れた中古車を再入荷します。"),
                 [this] { editor_->restock_used(), changed(); })
                .cross_hint = tr("choose", "执行", "執行", "実行");
    }

    // ---- Garage --------------------------------------------------------------------------------------------------------
    std::string car_figures(int slot) {
        const SaveEditor::Figures f = editor_->figures(slot);
        std::string out;
        if (f.hp) out = std::to_string(f.hp) + " " + f.power_unit;
        if (f.kg) out += (out.empty() ? "" : ", ") + with_commas(f.kg) + " kg";
        return out;
    }
    void build_garage() {
        GameState& s = state();
        const int count = s.garage_count();
        link(tr("Add a car", "添加车辆", "新增車輛", "車を追加"),
             times(count, "car", "cars", "辆车", "輛車", "台") + tr(" of 1,000", " / 1,000", " / 1,000", " / 1,000"),
             tr("Any car of the game, new, in the paint you choose. It can also be driven in Arcade mode.", "添加游戏内任意全新车辆及自选车漆，同时解锁街机模式驾驶。", "新增遊戲內任意全新車輛及自選車漆，同時解鎖街機模式駕駛。", "ゲーム内の任意の車を新車・好みの塗装で追加します。アーケードでも使用可能。"),
             [this] { pick_maker(); })
            .enabled = count < int(GameState::kGarageSize);
        if (s.riding_car >= 0) heading(tr("Your car now", "当前驾驶车辆", "目前駕駛車輛", "現在乗車中の車"));
        auto car_row = [&](int i) {
            const menu::GarageEntry& g = s.garage[size_t(i)];
            Row& r = link(editor_->car_name(g.car), car_figures(i), "", [this, i] { open_car(i); });
            const std::vector<SaveEditor::Paint> paints = editor_->paints(g.car);
            const int p = editor_->car_paint(i);
            if (p >= 0 && p < int(paints.size())) {
                r.swatch = true, std::copy_n(paints[size_t(p)].rgb, 3, r.rgb);
                r.hint = paints[size_t(p)].name;
            }
            r.hint += (r.hint.empty() ? "" : ". ") + with_commas(editor_->odometer(i)) + " " + editor_->distance_unit() +
                      tr(". Got on day ", " · 获得于第 ", " · 獲得於第 ", " · 入手：") + with_commas(editor_->got_on_day(i) + 1) +
                      tr(".", " 天。", " 天。", "日目。");
            r.car = g.car;
            r.square = [this, i] { remove_car(i); };
            r.square_hint = tr("{Square}: remove", "{Square}: 删除", "{Square}: 刪除", "{Square}: 削除");
        };
        if (s.riding_car >= 0 && size_t(s.riding_car) < s.garage.size() && s.garage[size_t(s.riding_car)].used) car_row(s.riding_car);
        heading(tr("The garage", "车库车辆", "車庫車輛", "ガレージ"));
        for (size_t i = 0; i < s.garage.size(); ++i)
            if (s.garage[i].used && int(i) != s.riding_car) car_row(int(i));
    }
    void remove_car(int slot) {
        const std::string name = editor_->car_name(state().garage[size_t(slot)].car);
        confirm_.open(std::string(tr("Remove the ", "确认从车库删除 ", "確認從車庫刪除 ", "ガレージから削除しますか：")) + name +
                          tr(" from the garage?", "？", "？", "") +
                          (slot == state().riding_car ? tr(" It is your car now.", "（这是你当前驾驶的车辆）", "（這是你目前駕駛的車輛）", "（現在乗車中の車です）") : ""),
                      {{tr("Remove it", "删除", "刪除", "削除する"),
                        [this, slot] {
                            editor_->remove_car(slot);
                            if (stack_.size() > 1) stack_.pop_back();
                            changed();
                        }},
                       {tr("Keep it", "保留", "保留", "残す"), [] {}}});
    }
    // Adding a car: its maker, the car, its paint; Triangle in each goes back to the list before, on the one chosen there.
    void pick_maker(int at = 0) {
        std::map<std::string, int> makers;
        for (const SaveEditor::CarKind& k : editor_->cars()) ++makers[k.maker];
        std::vector<ChoicePopup::Item> items{{tr("Every maker", "全部厂商", "全部廠商", "すべてのメーカー"), with_commas(s64(editor_->cars().size()))}};
        std::vector<std::string> names{""};
        for (const auto& [m, n] : makers) items.push_back({m, with_commas(n)}), names.push_back(m);
        picker_.open(tr("Add a car: whose?", "添加车辆：选择厂商", "新增車輛：選擇廠商", "車を追加：メーカー選択"), std::move(items), at, [this, names](int i) { pick_car(names[size_t(i)], i); });
    }
    // `maker_at`: the maker's place in pick_maker's list (back to it).
    void pick_car(const std::string& maker, int maker_at, int at = 0) {
        std::vector<ChoicePopup::Item> items;
        std::vector<std::string> labels;
        std::vector<const SaveEditor::CarKind*> cars;
        for (const SaveEditor::CarKind& k : editor_->cars())
            if (maker.empty() || k.maker == maker) cars.push_back(&k);
        std::sort(cars.begin(), cars.end(), [](const auto* a, const auto* b) { return a->maker != b->maker ? a->maker < b->maker : a->year != b->year ? a->year < b->year : a->name < b->name; });
        for (const SaveEditor::CarKind* k : cars) {
            ChoicePopup::Item it;
            it.label = k->name, it.note = k->price ? credits(k->price) : "", it.picture = k->label;
            items.push_back(std::move(it)), labels.push_back(k->label);
        }
        picker_.open(tr("Add a car: which?", "添加车辆：选择车型", "新增車輛：選擇車型", "車を追加：車種選択"), std::move(items), at, [this, maker, maker_at, labels](int i) {
            pick_paint(labels[size_t(i)], 0, tr("Add it in which paint?", "选择车漆颜色", "選擇車漆顏色", "ボディカラーを選択"), [this, label = labels[size_t(i)]](int paint) { add_car(label, paint); });
            if (picker_.active) picker_.back = [this, maker, maker_at, i] { pick_car(maker, maker_at, i); };
        });
        if (picker_.active) picker_.back = [this, maker_at] { pick_maker(maker_at); };
    }
    void pick_paint(const std::string& label, int now, const std::string& title, std::function<void(int)> f) {
        std::vector<ChoicePopup::Item> items;
        for (const SaveEditor::Paint& p : editor_->paints(label)) {
            ChoicePopup::Item it;
            it.label = p.name.empty() ? std::string(tr("Paint", "默认漆面", "預設漆面", "カラー")) : p.name, it.swatch = true, std::copy_n(p.rgb, 3, it.rgb), it.picture = label;
            items.push_back(std::move(it));
        }
        if (items.size() < 2) return f(0);
        if (now >= 0 && now < int(items.size())) items[size_t(now)].mark = true;
        picker_.open(title, std::move(items), now, std::move(f));
    }
    void add_car(const std::string& label, int paint) {
        const int slot = editor_->add_car(label, paint);
        if (slot < 0) return fail(tr("The garage is full.", "车库已满。", "車庫已滿。", "ガレージがいっぱいです。"));
        changed();
        open_car(slot);
    }
    void open_car(int slot) {
        push(editor_->car_name(state().garage[size_t(slot)].car), [this, slot] { build_car(slot); });
        page().car = state().garage[size_t(slot)].car;
    }
    void build_car(int slot) {
        SaveEditor& e = *editor_;
        GameState& s = state();
        if (size_t(slot) >= s.garage.size() || !s.garage[size_t(slot)].used) return;
        const menu::GarageEntry& g = s.garage[size_t(slot)];
        info(e.car_name(g.car), car_figures(slot));
        if (slot == s.riding_car) info(tr("Your car now", "当前驾驶车辆", "目前駕駛車輛", "現在の乗車車両"), tr("This one", "就是这辆", "就是這輛", "乗車中"));
        else link(tr("Your car now", "设为当前驾驶", "設為目前駕駛", "この車に乗る"), tr("Drive this one", "切换驾驶", "切換駕駛", "乗車する"),
                  tr("It becomes the car you are driving.", "将此车设为当前驾驶车辆。", "將此車設為目前駕駛車輛。", "現在乗車中の車に設定します。"),
                  [this, slot] { editor_->set_active(slot), changed(); }).cross_hint = tr("choose", "选择", "選擇", "選択");
        const std::vector<SaveEditor::Paint> paints = e.paints(g.car);
        const int paint = e.car_paint(slot);
        if (!paints.empty()) {
            Row r{Row::Kind::Choice, tr("Paint", "车漆", "車漆", "塗装"), paint >= 0 && paint < int(paints.size()) ? paints[size_t(paint)].name : "-", ""};
            if (paint >= 0 && paint < int(paints.size())) r.swatch = true, std::copy_n(paints[size_t(paint)].rgb, 3, r.rgb);
            r.enabled = paints.size() > 1;
            r.change = [this, slot, paint](int d) { editor_->set_car_paint(slot, paint + d), changed(); };
            r.activate = [this, slot, paint, label = g.car] { pick_paint(label, paint, tr("Paint", "车漆", "車漆", "塗装"), [this, slot](int p) { editor_->set_car_paint(slot, p), changed(); }); };
            rows_.push_back(std::move(r));
        }
        number(tr("Odometer", "里程表", "里程表", "走行距離"), e.odometer(slot), 0, e.max_odometer(), 1'000, [this, slot](s64 v) { editor_->set_odometer(slot, u32(v)); }, "",
               [this](s64 v) { return with_commas(v) + " " + editor_->distance_unit(); });
        number(tr("Got on day", "获得天数", "獲得天數", "入手日数"), e.got_on_day(slot) + 1, 1, e.days() + 1, 1, [this, slot](s64 v) { editor_->set_got_on_day(slot, int(v) - 1); }, "",
               [](s64 v) { return with_commas(v); });
        heading(tr("Condition", "车况", "車況", "コンディション"));
        if (e.no_wear(slot)) info(tr("This car does not wear", "此车无磨损", "此車無磨損", "この車は劣化しません"), "");
        else {
            choice(tr("Engine", "引擎状态", "引擎狀態", "エンジン"),
                   {tr("New, not run in", "全新未磨合", "全新未磨合", "新車（慣らし前）"), tr("Run in", "已磨合（巅峰）", "已磨合（巔峰）", "慣らし済み"), tr("Worn out", "已磨损", "已磨損", "劣化済み")},
                   int(e.engine(slot)), [this, slot](int i) { editor_->set_engine(slot, SaveEditor::Engine(i)); });
            auto worn = [](const char* none, const char* some) { return [none, some](s64 v) { return v == 0 ? std::string(none) : percent(int(v)) + " " + some; }; };
            number(tr("Oil", "机油", "機油", "オイル"), e.oil_used(slot), 0, 100, 5, [this, slot](s64 v) { editor_->set_oil_used(slot, int(v)); }, "",
                   worn(tr("Fresh", "全新", "全新", "新品"), tr("used", "已损耗", "已損耗", "劣化")));
            number(tr("Body stiffness", "车身刚性", "車身剛性", "ボディ剛性"), e.body_worn(slot), 0, 100, 5, [this, slot](s64 v) { editor_->set_body_worn(slot, int(v)); }, "",
                   worn(tr("As new", "如新", "如新", "良好"), tr("worn", "已疲劳", "已疲勞", "劣化")));
        }
        number(tr("Dirt", "车身污渍", "車身污漬", "汚れ"), e.dirt(slot), 0, 100, 10, [this, slot](s64 v) { editor_->set_dirt(slot, int(v)); }, "",
               [](s64 v) { return v == 0 ? std::string(tr("Clean", "干净", "乾淨", "きれい")) : percent(int(v)) + " " + tr("dirty", "脏污", "髒污", "汚れ"); });
        heading(tr("Parts and settings", "改装零件与调校", "改裝零件與調校", "パーツ・セッティング"));
        choice(tr("Settings sheet", "调校方案", "調校方案", "セッティングシート"), {"Set A", "Set B", "Set C"}, e.sheet(slot), [this, slot](int i) { editor_->set_sheet(slot, i); },
               tr("The parts fitted and the settings below are this sheet's.", "下方显示的已装零件与调校参数均属于此方案。", "下方顯示的已裝零件與調校參數均屬於此方案。", "以下の装着パーツと設定はこのシートに適用されます。"));
        link(tr("Parts", "零件", "零件", "パーツ"), "",
             tr("What is fitted and what the car has in stock.", "查看及修改已安装和已拥有的改装零件。", "檢視及修改已安裝與已擁有的改裝零件。", "装着中および所持パーツを編集します。"),
             [this, slot] { push(tr("Parts", "零件", "零件", "パーツ"), [this, slot] { build_parts(slot); }), page().car = state().garage[size_t(slot)].car; });
        link(tr("Settings", "调校参数", "調校參數", "セッティング"), "",
             tr("What the fitted parts let you set.", "调整当前已装零件支持的各项参数。", "調整目前已裝零件支援的各項參數。", "装着パーツで調整可能な設定を編集します。"),
             [this, slot] { push(tr("Settings", "调校参数", "調校參數", "セッティング"), [this, slot] { build_settings(slot); }), page().car = state().garage[size_t(slot)].car; });
        const char* kTires[4] = {
            tr("Wheels for road tires", "公路胎轮毂", "公路胎輪框", "ロードタイヤ用ホイール"),
            tr("Wheels for racing tires", "赛车胎轮毂", "賽車胎輪框", "レーシングタイヤ用ホイール"),
            tr("Wheels for dirt tires", "砂石胎轮毂", "砂石胎輪框", "ダートタイヤ用ホイール"),
            tr("Wheels for snow tires", "雪地胎轮毂", "雪地胎輪框", "スノータイヤ用ホイール"),
        };
        const char* kOwnWheel = tr("The car's own", "原厂轮毂", "原廠輪框", "純正ホイール");
        if (e.wheels_allowed(slot))
            for (int c = 0; c < 4; ++c)
                link(kTires[c], extra_name(e.wheels(), e.wheel(slot, c), kOwnWheel), "",
                     [this, slot, c, title = std::string(kTires[c]), kOwnWheel] {
                         pick_extra(title, editor_->wheels(), editor_->wheel(slot, c), kOwnWheel, [this, slot, c](const std::string& l) { editor_->set_wheel(slot, c, l); });
                     });
        const char* kNoWing = tr("None, or the car's own", "无或原厂尾翼", "無或原廠尾翼", "なし／純正");
        if (e.wing_allowed(slot))
            link(tr("Wing", "尾翼", "尾翼", "ウィング"), extra_name(e.wings(), e.wing(slot), kNoWing), "",
                 [this, slot, kNoWing] { pick_extra(tr("Wing", "尾翼", "尾翼", "ウィング"), editor_->wings(), editor_->wing(slot), kNoWing, [this, slot](const std::string& l) { editor_->set_wing(slot, l); }); });
        heading("");
        link(tr("Remove this car", "删除此车", "刪除此車", "この車を削除"), "", "", [this, slot] { remove_car(slot); }).cross_hint = tr("choose", "执行", "執行", "実行");
    }
    static std::string extra_name(const std::vector<SaveEditor::Extra>& all, const std::string& label, const char* none) {
        if (label.empty()) return none;
        for (const SaveEditor::Extra& x : all)
            if (x.label == label) return x.name;
        return label;
    }
    void pick_extra(const std::string& title, const std::vector<SaveEditor::Extra>& all, const std::string& now, const char* none, std::function<void(const std::string&)> f) {
        std::vector<ChoicePopup::Item> items{{none, ""}};
        std::vector<std::string> labels{""};
        int at = 0;
        for (const SaveEditor::Extra& x : all) {
            if (x.label == now) at = int(items.size());
            items.push_back({x.name, ""}), labels.push_back(x.label);
        }
        items[size_t(at)].mark = true;
        picker_.open(title, std::move(items), at, [this, labels, f = std::move(f)](int i) { f(labels[size_t(i)]), changed(); });
    }
    void build_parts(int slot) {
        link(tr("Have every part", "拥有全部可装零件", "擁有全部可裝零件", "全パーツを所持"), "",
             tr("Every part this car can take is in stock. Work on the engine and the body is not done by it.", "将该车所有可购买的改装件加入库存（不含不可逆的引擎与车身加工）。", "將該車所有可購買的改裝件加入庫存（不含不可逆的引擎與車身加工）。", "装着可能な全パーツを所持状態にします（不可逆のエンジン・ボディ加工は除く）。"),
             [this, slot] { editor_->own_all_parts(slot), changed(); }).cross_hint = tr("choose", "执行", "執行", "実行");
        bool work = false;
        for (const SaveEditor::PartKind& k : editor_->parts(slot)) {
            if (k.permanent && !work) heading(tr("Work that is not undone in the game", "不可逆改装（游戏内无法撤回）", "不可逆改裝（遊戲內無法撤回）", "不可逆チューニング")), work = true;
            std::vector<std::string> names;
            for (const SaveEditor::PartOption& o : k.options) names.push_back(o.name);
            const int type = k.type;
            std::vector<int> categories;
            for (const SaveEditor::PartOption& o : k.options) categories.push_back(o.category);
            int owned = 0;
            for (const SaveEditor::PartOption& o : k.options) owned += o.owned;
            std::string part_hint;
            if (!k.permanent) {
                part_hint = std::string(tr("A part that is fitted is in stock from then on. In stock: ", "已安装的零件会自动保留在库存中。已拥有：", "已安裝的零件會自動保留在庫存中。已擁有：", "装着したパーツは所持済みになります。所持：")) +
                            std::to_string(owned) + tr(" of ", " / ", " / ", " / ") + std::to_string(k.options.size()) + ".";
            }
            Row& r = choice(k.name, names, k.fitted, [this, slot, type, categories](int i) { editor_->fit_part(slot, type, categories[size_t(i)]); }, part_hint);
            r.activate = [this, slot, type, kind = k] {
                std::vector<ChoicePopup::Item> items;
                for (const SaveEditor::PartOption& o : kind.options) {
                    ChoicePopup::Item it;
                    it.label = o.name, it.mark = o.fitted,
                    it.note = o.fitted ? (kind.permanent ? tr("now", "当前", "目前", "現在") : tr("fitted", "已装", "已裝", "装着中"))
                                       : kind.permanent ? ""
                                                        : o.owned ? tr("in stock", "已拥有", "已擁有", "所持") : tr("not in stock", "未拥有", "未擁有", "未所持");
                    items.push_back(std::move(it));
                }
                picker_.open(kind.name, std::move(items), kind.fitted, [this, slot, type, kind](int i) { editor_->fit_part(slot, type, kind.options[size_t(i)].category), changed(); });
            };
            if (!k.permanent) {
                r.square = [this, slot, type, options = k.options] {
                    // In stock or not, all of this kind's parts but the fitted one.
                    bool missing = false;
                    for (const SaveEditor::PartOption& o : options) missing = missing || !o.owned;
                    for (const SaveEditor::PartOption& o : options)
                        if (o.category > 0 || missing) editor_->own_part(slot, type, o.category, missing);
                    changed();
                };
                r.square_hint = owned < int(k.options.size())
                                    ? tr("{Square}: have them all", "{Square}: 全部拥有", "{Square}: 全部擁有", "{Square}: すべて所持")
                                    : tr("{Square}: have only the fitted one", "{Square}: 仅留已装", "{Square}: 僅留已裝", "{Square}: 装着中のみ");
            }
        }
    }
    void build_settings(int slot) {
        const std::vector<SaveEditor::Setting> all = editor_->settings(slot);
        if (all.empty()) info(tr("The fitted parts have nothing to set", "当前已装零件没有可调参数", "目前已裝零件沒有可調參數", "調整可能なパーツがありません"), "");
        std::string group;
        for (const SaveEditor::Setting& s : all) {
            if (s.group != group) heading(s.group), group = s.group;
            Row r{Row::Kind::Number, s.name, editor_->setting_text(s), ""};
            SaveEditor::Setting lo = s, hi = s;
            lo.value = s.lo, hi.value = s.hi;
            r.hint = editor_->setting_text(lo) + tr(" to ", " 至 ", " 至 ", " ～ ") + editor_->setting_text(hi);
            auto put = [this, slot, s](s64 v) {
                v = std::clamp<s64>(v, s.lo, s.hi);
                if (v != s.value) editor_->set_setting(slot, s, s32(v)), changed();
            };
            const int step = s.hi - s.lo > 400 ? 10 : 1;
            r.change = [put, s, step](int d) { put(s64(s.value) + d * step); };
            // (Typed as the page shows it when that is a whole number from 0 on.)
            if (s.decimals == 0 && s.lo + s.offset >= 0)
                r.activate = [this, put, s] { pad_.open(s.name, s.value + s.offset, s.lo + s.offset, s.hi + s.offset, false, [put, s](s64 v) { put(v - s.offset); }); };
            rows_.push_back(std::move(r));
        }
    }

    // ---- Licenses ------------------------------------------------------------------------------------------------------
    static std::string medal_name(int m) {
        return m == SaveEditor::kGold ? tr("Gold", "金杯", "金盃", "ゴールド")
             : m == SaveEditor::kSilver ? tr("Silver", "银杯", "銀盃", "シルバー")
             : m == SaveEditor::kBronze ? tr("Bronze", "铜杯", "銅盃", "ブロンズ")
                                        : tr("No medal", "无奖牌", "無獎牌", "なし");
    }
    static std::vector<ChoicePopup::Item> medal_items() {
        return {{medal_name(SaveEditor::kGold), ""}, {medal_name(SaveEditor::kSilver), ""}, {medal_name(SaveEditor::kBronze), ""}, {medal_name(SaveEditor::kNone), ""}};
    }
    static std::string medal_summary(int g, int s, int b) {
        switch (ui_lang()) {
        case UiLang::ZhCn: return std::to_string(g) + " 金、" + std::to_string(s) + " 银、" + std::to_string(b) + " 铜";
        case UiLang::ZhTw: return std::to_string(g) + " 金、" + std::to_string(s) + " 銀、" + std::to_string(b) + " 銅";
        case UiLang::Ja: return "金" + std::to_string(g) + " 銀" + std::to_string(s) + " 銅" + std::to_string(b);
        default: return std::to_string(g) + " gold, " + std::to_string(s) + " silver, " + std::to_string(b) + " bronze";
        }
    }
    void build_licenses() {
        link(tr("Every license, every test", "全部驾照全部考核", "全部駕照全部考核", "全ライセンス・全試験"), "",
             tr("One medal for all tests.", "将所有驾照考核统一设为同一奖牌。", "將所有駕照考核統一設為同一獎牌。", "全試験に同じメダルを一括設定します。"),
             [this] {
                 picker_.open(tr("Every test of every license", "批量设置全部驾照考核", "批次設定全部駕照考核", "全ライセンスの全試験"), medal_items(), 0, [this](int i) {
                     for (const SaveEditor::License& l : editor_->licenses()) set_license(l, SaveEditor::Medal(3 - i));
                     changed();
                 });
             });
        for (size_t k = 0; k < editor_->licenses().size(); ++k) {
            const SaveEditor::License& l = editor_->licenses()[k];
            int n[4] = {};
            for (const SaveEditor::LicenseTest& t : l.tests) ++n[editor_->medal(t)];
            std::string value = medal_summary(n[3], n[2], n[1]);
            Row& r = link(l.name, value,
                          l.category == "l0c" ? ""
                                              : editor_->license_held(l) ? tr("The license is held.", "已取得此驾照。", "已取得此駕照。", "ライセンス取得済み。")
                                                                         : tr("The license is not held yet.", "尚未取得此驾照。", "尚未取得此駕照。", "ライセンス未取得。"),
                          [this, k] { push(editor_->licenses()[k].name, [this, k] { build_license(k); }); });
            r.accent = l.category != "l0c" && editor_->license_held(l);
        }
    }
    void set_license(const SaveEditor::License& l, SaveEditor::Medal m) {
        for (const SaveEditor::LicenseTest& t : l.tests) {
            // (The coffee breaks have no bronze: the least they give.)
            SaveEditor::Medal to = m;
            while (to != SaveEditor::kNone && !t.limit[to] && to < SaveEditor::kGold) to = SaveEditor::Medal(to + 1);
            editor_->set_medal(t, to);
        }
    }
    void build_license(size_t k) {
        const SaveEditor::License& l = editor_->licenses()[k];
        info(l.name, l.category == "l0c" ? "" : editor_->license_held(l) ? tr("Held", "已取得", "已取得", "取得済み") : tr("Not held", "未取得", "未取得", "未取得"));
        link(tr("Every test", "本组全部考核", "本組全部考核", "すべての試験"), "",
             tr("One medal for all tests of this license.", "为此驾照的全部考核设置同一奖牌。", "為此駕照的全部考核設定同一獎牌。", "このライセンスの全試験に同じメダルを設定します。"),
             [this, k] {
                 picker_.open(std::string(tr("Every test: ", "全部考核：", "全部考核：", "全試験：")) + editor_->licenses()[k].name, medal_items(), 0,
                              [this, k](int i) { set_license(editor_->licenses()[k], SaveEditor::Medal(3 - i)), changed(); });
             });
        for (size_t i = 0; i < l.tests.size(); ++i) {
            const SaveEditor::LicenseTest& t = l.tests[i];
            std::vector<std::string> names{medal_name(SaveEditor::kNone)};
            std::vector<int> medals{0};
            for (int m = 1; m <= 3; ++m)
                if (t.limit[m] || m == SaveEditor::kGold) names.push_back(medal_name(m)), medals.push_back(m);
            const int now = int(std::find(medals.begin(), medals.end(), int(editor_->medal(t))) - medals.begin());
            const u32 best = editor_->best_time(t);
            for (std::string& n : names)
                if (best != menu::kNoTime) n += ", " + time_text(best);
            std::string hint;
            for (int m = 3; m >= 1; --m)
                if (t.limit[m]) hint += (hint.empty() ? "" : ", ") + medal_name(m) + " " + time_text(t.limit[m]);
            hint += ".";
            Row& r = choice(std::to_string(i + 1) + ". " + t.name, names, now < int(names.size()) ? now : 0, [this, k, i, medals](int c) { editor_->set_medal(editor_->licenses()[k].tests[i], SaveEditor::Medal(medals[size_t(c)])); }, hint);
            r.accent = editor_->medal(t) == SaveEditor::kGold;
            if (const u32 most = t.limit[SaveEditor::kBronze]) {
                r.activate = [this, k, i, most, best] {
                    pad_.open(tr("Best time", "最佳成绩", "最佳成績", "ベストタイム"), best == menu::kNoTime ? most : best, 1'000, most, true, [this, k, i](s64 v) {
                        if (editor_->set_time(editor_->licenses()[k].tests[i], u32(v))) changed();
                    });
                };
                r.cross_hint = tr("type the best time", "输入成绩", "輸入成績", "タイム入力");
            }
        }
    }

    // ---- Events --------------------------------------------------------------------------------------------------------
    void build_events() {
        link(tr("Every event", "全部赛事", "全部賽事", "すべてのイベント"), "",
             tr("Win or clear all of them.", "批量将所有赛事设为获胜或清空记录。", "批次將所有賽事設為獲勝或清空紀錄。", "全イベントを一括優勝またはクリアします。"),
             [this] {
                 confirm_.open(tr("Every race of every event", "全部赛事的全部比赛", "全部賽事的全部比賽", "全イベントの全レース"),
                               {{tr("Win every race", "全部设为冠军", "全部設為冠軍", "すべて優勝にする"), [this] { editor_->win_all(true), changed(); }},
                                {tr("Clear every result", "清空全部成绩", "清空全部成績", "結果をすべて消去"), [this] { editor_->win_all(false), changed(); }},
                                {tr("Leave them", "取消", "取消", "キャンセル"), [] {}}});
             });
        for (size_t i = 0; i < editor_->events().size(); ++i) {
            const SaveEditor::EventList& l = editor_->events()[i];
            int won = 0;
            for (const SaveEditor::Event& e : l.events) won += editor_->won(e);
            const std::string val = ui_lang() == UiLang::En
                                        ? std::to_string(won) + " of " + std::to_string(l.events.size()) + " won"
                                        : std::to_string(won) + " / " + std::to_string(l.events.size()) + tr("", " 胜", " 勝", " 勝");
            Row& r = link(l.title, val, "", [this, i] { push(editor_->events()[i].title, [this, i] { build_event_list(i); }); });
            r.accent = won == int(l.events.size());
        }
    }
    std::string event_state(const SaveEditor::Event& e) {
        if (editor_->won(e)) return tr("Won", "已获胜", "已獲勝", "優勝済み");
        if (!editor_->entered(e)) return tr("Not run", "未参加", "未參加", "未挑戦");
        int won = 0;
        for (const SaveEditor::EventRace& r : e.races) won += editor_->place(r.unit) == 0;
        if (ui_lang() == UiLang::En) return std::to_string(won) + " of " + times(int(e.races.size()), "race", "races") + " won";
        return std::to_string(won) + " / " + std::to_string(e.races.size()) + tr("", " 场获胜", " 場獲勝", " 戦優勝");
    }
    void build_event_list(size_t l) {
        const SaveEditor::EventList& list = editor_->events()[l];
        link(tr("Every event here", "本组全部赛事", "本組全部賽事", "このグループの全イベント"), "",
             tr("Win or clear all of them.", "批量设为获胜或清空记录。", "批次設為獲勝或清空紀錄。", "一括優勝またはクリアします。"),
             [this, l] {
                 auto all = [this, l](bool on) {
                     for (const SaveEditor::Event& e : editor_->events()[l].events) editor_->set_won(e, on);
                     changed();
                 };
                 confirm_.open(editor_->events()[l].title,
                               {{tr("Win every race", "全部设为冠军", "全部設為冠軍", "すべて優勝にする"), [all] { all(true); }},
                                {tr("Clear every result", "清空全部成绩", "清空全部成績", "結果をすべて消去"), [all] { all(false); }},
                                {tr("Leave them", "取消", "取消", "キャンセル"), [] {}}});
             });
        for (size_t i = 0; i < list.events.size(); ++i) {
            const SaveEditor::Event& e = list.events[i];
            std::string h = e.championship
                                ? std::string(tr("A championship of ", "锦标赛共 ", "錦標賽共 ", "チャンピオンシップ全")) + times(int(e.races.size()), "race", "races", "场比赛", "場比賽", "戦") + "."
                                : times(int(e.races.size()), "race", "races", "场比赛", "場比賽", "戦") + ".";
            Row& r = link(e.name, event_state(e), h,
                          [this, l, i] { push(editor_->events()[l].events[i].name, [this, l, i] { build_event(l, i); }); });
            r.accent = editor_->won(e);
            if (!e.prize.empty()) r.hint += std::string(tr(" Prize car: ", " 奖励车：", " 獎勵車：", " プレゼントカー：")) + editor_->car_name(e.prize) + ".", r.car = e.prize;
        }
    }
    std::vector<std::string> place_names(int now) {
        std::vector<std::string> out{tr("Not run", "未参加", "未參加", "未挑戦")};
        for (int p = 0; p < 6; ++p)
            out.push_back(ordinal(p) + (p == 0 ? tr(", gold", "（金）", "（金）", "（金）")
                                       : p == 1 ? tr(", silver", "（银）", "（銀）", "（銀）")
                                       : p == 2 ? tr(", bronze", "（铜）", "（銅）", "（銅）")
                                                : ""));
        if (now == SaveEditor::kOther) out.push_back(tr("Run, no place", "已跑无名次", "已跑無名次", "完走（順位なし）"));
        return out;
    }
    void build_event(size_t l, size_t i) {
        const SaveEditor::Event& e = editor_->events()[l].events[i];
        link(editor_->won(e) ? tr("Clear this event", "清空本赛事成绩", "清空本賽事成績", "このイベントを消去") : tr("Win this event", "通关本赛事", "通關本賽事", "このイベントを優勝"),
             event_state(e),
             e.championship ? tr("Every race of it and the championship.", "包含该赛事的每场比赛及锦标赛总成绩。", "包含該賽事的每場比賽及錦標賽總成績。", "全レースとチャンピオンシップ結果に適用されます。")
                            : tr("Every race of it.", "包含该赛事的每一场比赛。", "包含該賽事的每一場比賽。", "このイベントの全レースに適用されます。"),
             [this, l, i] {
                 const SaveEditor::Event& ev = editor_->events()[l].events[i];
                 editor_->set_won(ev, !editor_->won(ev)), changed();
             }).cross_hint = tr("choose", "执行", "執行", "実行");
        if (e.championship) {
            const int p = editor_->place(e.unit);
            choice(tr("The championship", "锦标赛总冠军", "錦標賽總冠軍", "チャンピオンシップ"),
                   {tr("Not won", "未获胜", "未獲勝", "未優勝"), tr("Won", "已获胜", "已獲勝", "優勝済み")},
                   p == 0, [this, l, i](int v) { editor_->set_series(editor_->events()[l].events[i], v ? 0 : SaveEditor::kNotRun); });
        }
        if (!e.prize.empty()) {
            Row& r = choice(std::string(tr("Prize car: ", "奖励车：", "獎勵車：", "プレゼントカー：")) + editor_->car_name(e.prize),
                            {tr("Not waiting", "未待领取", "未待領取", "なし"), tr("Waiting", "待领取", "待領取", "受取待ち")},
                            editor_->prize_waiting(e), [this, l, i](int v) { editor_->set_prize_waiting(editor_->events()[l].events[i], v == 1); },
                            tr("A waiting prize car is given when you next go to Gran Turismo mode, or on the Prizes page here.",
                               "处于待领取状态的奖励车会在下次进入 GT 模式时发放，也可在本编辑器的“奖品”页直接领取。",
                               "處於待領取狀態的獎勵車會在下次進入 GT 模式時發放，也可在本編輯器的「獎品」頁直接領取。",
                               "受取待ちの車は次回GTモード突入時、または「プレゼント」タブから受け取れます。"));
            r.enabled = editor_->won(e), r.car = e.prize;
        }
        heading(e.championship ? tr("Races (the best place in each)", "各场比赛（最佳名次）", "各場比賽（最佳名次）", "各レース（最高順位）") : tr("Races", "各场比赛", "各場比賽", "各レース"));
        for (size_t k = 0; k < e.races.size(); ++k) {
            const int now = editor_->place(e.races[k].unit);
            const std::vector<std::string> names = place_names(now);
            Row& r = choice(std::to_string(k + 1) + ". " + e.races[k].name, names, now == SaveEditor::kOther ? 7 : now + 1, [this, l, i, k](int v) {
                if (v < 7) editor_->set_place(editor_->events()[l].events[i], int(k), v - 1);
            });
            r.accent = now == 0;
        }
        heading(tr("A-spec points (the best of each race)", "A-spec 积分（各场最高分）", "A-spec 積分（各場最高分）", "A-spec ポイント（各戦最高）"));
        for (const SaveEditor::EventRace& race : e.races) score_row(race.name, race.unit);
        if (e.championship) score_row(tr("The championship", "锦标赛总计", "錦標賽總計", "チャンピオンシップ"), e.unit);
    }
    void score_row(const std::string& name, int unit) {
        const int now = editor_->score(unit);
        Row& r = number(name, now, 0, std::max(SaveEditor::kMaxScore, now), 10, [this, unit](s64 v) { editor_->set_score(unit, int(v)); }, "", [](s64 v) { return std::to_string(v) + " pts"; });
        r.enabled = editor_->place(unit) != SaveEditor::kNotRun;
    }

    // ---- Missions ------------------------------------------------------------------------------------------------------
    void build_missions() {
        link(tr("Every mission", "全部驾驶任务", "全部駕駛任務", "すべてのミッション"), "",
             tr("First in all of them, or none run.", "将所有驾驶任务设为第一名或全部清空。", "將所有駕駛任務設為第一名或全部清空。", "全ミッションを一括クリアまたはリセットします。"),
             [this] {
                 auto all = [this](int place) {
                     for (const SaveEditor::Mission& m : editor_->missions()) editor_->set_mission(m, place);
                     changed();
                 };
                 confirm_.open(tr("Every driving mission", "全部驾驶任务", "全部駕駛任務", "すべてのミッションレース"),
                               {{tr("First in every mission", "全部设为第一名", "全部設為第一名", "すべて1位にする"), [all] { all(0); }},
                                {tr("Clear every result", "清空全部成绩", "清空全部成績", "結果をすべて消去"), [all] { all(SaveEditor::kNotRun); }},
                                {tr("Leave them", "取消", "取消", "キャンセル"), [] {}}});
             });
        for (size_t i = 0; i < editor_->missions().size(); ++i) {
            const SaveEditor::Mission& m = editor_->missions()[i];
            const int now = editor_->place(m.unit);
            Row& r = choice(std::to_string(i + 1) + ". " + m.name, place_names(now), now == SaveEditor::kOther ? 7 : now + 1, [this, i](int v) {
                if (v < 7) editor_->set_mission(editor_->missions()[i], v - 1);
            }, m.course);
            r.accent = now == 0;
            r.activate = [this, i] {
                const int unit = editor_->missions()[i].unit;
                if (editor_->place(unit) == SaveEditor::kNotRun) return;
                pad_.open(tr("A-spec points", "A-spec 积分", "A-spec 積分", "A-spec ポイント"), editor_->score(unit), 0, std::max(SaveEditor::kMaxScore, editor_->score(unit)), false, [this, unit](s64 v) { editor_->set_score(unit, int(v)), changed(); });
            };
            r.hint += std::string(tr(". A-spec points: ", " · A-spec 积分：", " · A-spec 積分：", " · A-spec ポイント：")) + std::to_string(editor_->score(m.unit)) + ".";
            r.cross_hint = tr("type the A-spec points", "输入积分", "輸入積分", "ポイント入力");
        }
    }

    // ---- Prizes --------------------------------------------------------------------------------------------------------
    void build_prizes() {
        const int waiting = editor_->presents_waiting();
        Row& r = link(tr("Receive the prize cars earned", "领取已获得的奖励车", "領取已獲得的獎勵車", "獲得済みプレゼントカーを受け取る"),
                      waiting ? times(waiting, "car", "cars", "辆待领", "輛待領", "台") : std::string(tr("none waiting", "无待领", "無待領", "なし")),
                      tr("They go into the garage now, a day passing for each as in the game. Else the game gives them when you next go to Gran Turismo mode.",
                         "立即将奖励车放入车库（每辆车增加 1 天，与游戏内一致）；否则将在下次进入 GT 模式时发放。",
                         "立即將獎勵車放入車庫（每輛車增加 1 天，與遊戲內一致）；否則將在下次進入 GT 模式時發放。",
                         "今すぐガレージへ追加します（1台につき1日経過）。実行しない場合は次回GTモードで付与されます。"),
                      [this] {
                          bool full = false;
                          const int got = editor_->receive_presents(&full);
                          changed();
                          done(times(got, "prize car", "prize cars", "辆奖励车", "輛獎勵車", "台のプレゼントカー") +
                               tr(" received.", " 已领取。", " 已領取。", "を受け取りました。") +
                               (full ? tr(" The garage is full: the rest could not be kept.", " 车库已满，剩余车辆未能保留。", " 車庫已滿，剩餘車輛未能保留。", " ガレージが満車のため残りは受け取れませんでした。") : ""));
                      });
        r.enabled = waiting > 0, r.cross_hint = tr("receive them", "领取", "領取", "受取");
        int events = 0, set = 0;
        for (const SaveEditor::EventList& l : editor_->events())
            for (const SaveEditor::Event& e : l.events)
                if (!e.prize.empty() && editor_->won(e)) ++events, set += editor_->prize_waiting(e);
        const std::string wait_val = ui_lang() == UiLang::En
                                         ? std::to_string(set) + " of " + std::to_string(events) + " waiting"
                                         : std::to_string(set) + " / " + std::to_string(events) + tr("", " 待领", " 待領", " 待ち");
        Row& w = link(tr("Prize cars of the events won", "已胜赛事的奖励车", "已勝賽事的獎勵車", "優勝済みイベントのプレゼントカー"), wait_val,
                      tr("Have the prize car of every event won waiting again.", "让所有已获胜赛事的奖励车重新进入待领取状态。", "讓所有已獲勝賽事的獎勵車重新進入待領取狀態。", "優勝済みイベントのプレゼントカーをすべて受取待ちにします。"),
                      [this] { editor_->all_prizes_waiting(), changed(); });
        w.enabled = set < events, w.cross_hint = tr("choose", "执行", "執行", "実行");
        heading(tr("Given once each", "一次性达成奖励", "一次性達成獎勵", "一度限りの特典"));
        for (size_t i = 0; i < editor_->presents().size(); ++i) {
            const SaveEditor::Present& p = editor_->presents()[i];
            const bool given = editor_->present_given(p);
            const bool earned = !given && editor_->present_earned(p);
            Row& row = choice(p.what,
                              {earned ? tr("Earned, waiting", "已达成，待领", "已達成，待領", "達成・受取待ち") : tr("Not given yet", "未发放", "未發放", "未取得"),
                               tr("Given", "已发放", "已發放", "取得済み")},
                              given, [this, i](int v) { editor_->set_present_given(editor_->presents()[i], v == 1); },
                              std::string(tr("For: ", "条件：", "條件：", "条件：")) + p.how + ".");
            row.accent = earned, row.car = p.car;
        }
    }

    // ---- Records -------------------------------------------------------------------------------------------------------
    void build_records() {
        std::vector<SaveEditor::CourseRecord> all = editor_->course_records();
        int shown = 0;
        for (const SaveEditor::CourseRecord& r : all) {
            if (r.entries.empty()) continue;
            ++shown;
            link(r.name, record_value(r, 0),
                 times(int(r.entries.size()), "time", "times", "条记录", "條紀錄", "件の記録") + tr(" kept.", "。", "。", "。"),
                 [this, at = r.at, machine = r.machine, name = r.name] { push(name, [this, at, machine] { build_record(at, machine); }); });
        }
        if (!shown) info(tr("No times are kept yet", "暂无圈速记录", "暫無圈速紀錄", "まだ記録がありません"), "");
    }
    std::string record_value(const SaveEditor::CourseRecord& r, size_t i) {
        if (i >= r.entries.size()) return "";
        if (!r.speed) return time_text(r.entries[i].value);
        float v;
        std::memcpy(&v, &r.entries[i].value, 4);
        const GameState::Unit u = state().velocity_unit();
        return std::to_string(int(v * 3.6f * u.factor)) + " " + u.name;
    }
    void build_record(size_t at, bool machine) {
        for (const SaveEditor::CourseRecord& r : editor_->course_records()) {
            if (r.at != at || r.machine != machine) continue;
            for (size_t i = 0; i < r.entries.size(); ++i) {
                Row& row = link(std::to_string(i + 1) + ". " + (r.entries[i].car.empty() ? "-" : r.entries[i].car), record_value(r, i),
                                r.entries[i].date.empty() ? "" : std::string(tr("Set on ", "创于 ", "創於 ", "記録日：")) + r.entries[i].date + ".",
                                [this, r, i] {
                                    confirm_.open(tr("Delete this time?", "确认删除此记录？", "確認刪除此紀錄？", "この記録を削除しますか？"),
                                                  {{tr("Delete it", "删除", "刪除", "削除する"), [this, r, i] { editor_->delete_entry(r, i), changed(); }},
                                                   {tr("Keep it", "保留", "保留", "残す"), [] {}}});
                                });
                row.cross_hint = tr("delete it", "删除", "刪除", "削除");
            }
            if (r.entries.empty()) info(tr("No times are kept", "暂无记录", "暫無紀錄", "記録はありません"), "");
            else
                link(tr("Delete every time", "删除全部记录", "刪除全部紀錄", "すべての記録を削除"), "", "", [this, r] {
                    confirm_.open(std::string(tr("Delete every time of ", "删除此赛道的全部记录：", "刪除此賽道的全部紀錄：", "全記録を削除しますか：")) + r.name + "?",
                                  {{tr("Delete them", "全部删除", "全部刪除", "すべて削除"), [this, r] { editor_->clear_record(r), changed(); }},
                                   {tr("Keep them", "保留", "保留", "残す"), [] {}}});
                });
        }
    }

    // ---- Arcade --------------------------------------------------------------------------------------------------------
    void build_arcade() {
        choice(tr("Everything in Arcade mode", "街机模式全部解锁", "街機模式全部解鎖", "アーケード全解放"),
               {tr("As opened below", "按下方单独解锁", "依下方單獨解鎖", "個別設定に従う"), tr("All open", "全部解锁", "全部解鎖", "すべて解放")},
               state().all_available, [this](int i) { state().all_available = i == 1; },
               tr("Every car and course, whatever is opened below.", "解锁所有车辆与赛道，无视下方单独设置。", "解鎖所有車輛與賽道，無視下方單獨設定。", "個別設定に関わらず全車種・全コースを解放します。"));
        const int cars = int(editor_->cars().size());
        const std::string cars_val = ui_lang() == UiLang::En
                                         ? with_commas(s64(editor_->cars_open())) + " of " + with_commas(cars) + " open"
                                         : with_commas(s64(editor_->cars_open())) + " / " + with_commas(cars) + tr("", " 已解锁", " 已解鎖", " 解放");
        link(tr("Cars", "车辆", "車輛", "車種"), cars_val, "", [this] { push(tr("Cars in Arcade mode", "街机模式车辆", "街機模式車輛", "アーケード車種"), [this] { build_arcade_cars(); }); });
        int open = 0;
        for (const SaveEditor::Course& c : editor_->courses()) open += editor_->course_open(c);
        const std::string crs_val = ui_lang() == UiLang::En
                                        ? std::to_string(open) + " of " + std::to_string(editor_->courses().size()) + " open"
                                        : std::to_string(open) + " / " + std::to_string(editor_->courses().size()) + tr("", " 已解锁", " 已解鎖", " 解放");
        link(tr("Courses and photo places", "赛道与拍照地点", "賽道與拍照地點", "コース・フォトスポット"), crs_val,
             tr("In Arcade and Gran Turismo mode.", "适用于街机模式与 GT 模式。", "適用於街機模式與 GT 模式。", "アーケードとGTモードの両方に適用されます。"),
             [this] { push(tr("Courses", "赛道", "賽道", "コース"), [this] { build_courses(); }); });
    }
    void build_courses() {
        link(tr("Every course", "全部赛道", "全部賽道", "すべてのコース"), "", "", [this] {
            confirm_.open(tr("Every course and photo place", "全部赛道与拍照地点", "全部賽道與拍照地點", "全コースとフォトスポット"),
                          {{tr("Open them all", "全部解锁", "全部解鎖", "すべて解放"), [this] { editor_->open_all_courses(true), changed(); }},
                           {tr("Close them all", "全部锁定", "全部鎖定", "すべてロック"), [this] { editor_->open_all_courses(false), changed(); }},
                           {tr("Leave them", "取消", "取消", "キャンセル"), [] {}}});
        });
        for (size_t i = 0; i < editor_->courses().size(); ++i) {
            const SaveEditor::Course& c = editor_->courses()[i];
            Row& r = choice(c.name, {tr("Closed", "未解锁", "未解鎖", "ロック"), tr("Open", "已解锁", "已解鎖", "解放")}, editor_->course_open(c), [this, i](int v) { editor_->set_course_open(editor_->courses()[i], v == 1); });
            r.accent = editor_->course_open(c);
        }
    }
    void build_arcade_cars() {
        link(tr("Every car", "全部车辆", "全部車輛", "すべての車種"), "", "", [this] {
            confirm_.open(tr("Every car in Arcade mode", "街机模式全部车辆", "街機模式全部車輛", "アーケードモードの全車種"),
                          {{tr("Open them all", "全部解锁", "全部解鎖", "すべて解放"), [this] { editor_->open_all_cars(true), changed(); }},
                           {tr("Only the garage's cars", "仅限车库已有车辆", "僅限車庫已有車輛", "ガレージ所持車のみ"), [this] { editor_->open_all_cars(false), changed(); }},
                           {tr("Leave them", "取消", "取消", "キャンセル"), [] {}}});
        });
        std::map<std::string, std::pair<int, int>> makers; // open, all
        for (const SaveEditor::CarKind& k : editor_->cars()) ++makers[k.maker].second, makers[k.maker].first += int(state().available_cars.count(k.label));
        for (const auto& [m, n] : makers) {
            const std::string mv = ui_lang() == UiLang::En
                                       ? std::to_string(n.first) + " of " + std::to_string(n.second) + " open"
                                       : std::to_string(n.first) + " / " + std::to_string(n.second) + tr("", " 已解锁", " 已解鎖", " 解放");
            link(m, mv, "", [this, m = m] {
                push(m, [this, m] {
                    for (const SaveEditor::CarKind& k : editor_->cars())
                        if (k.maker == m) {
                            const bool on = state().available_cars.count(k.label) > 0;
                            choice(k.name, {tr("Closed", "未解锁", "未解鎖", "ロック"), tr("Open", "已解锁", "已解鎖", "解放")}, on, [this, label = k.label](int v) { editor_->set_car_open(label, v == 1); }).accent = on;
                            rows_.back().car = k.label;
                        }
                });
            });
        }
    }

    // ---- Prologue ------------------------------------------------------------------------------------------------------
    void build_prologue() {
        menu::PrologueSaveEditor& e = *prologue_editor_;
        link(tr("Name", "玩家名称", "玩家名稱", "名前"), e.state().username,
             tr("The letters your results are entered under.", "记录成绩时显示的名称。", "紀錄成績時顯示的名稱。", "記録に登録される名前。"),
             [this] { text_.open(tr("Name", "玩家名称", "玩家名稱", "名前"), prologue_editor_->state().username, menu::PrologueSaveEditor::kNameLetters, [this](const std::string& v) { prologue_editor_->set_name(v), changed(); }); });
        int n[4] = {};
        for (const auto& t : e.tests()) ++n[t.medal];
        info(tr("License tests", "驾照考核", "駕照考核", "ライセンス試験"), medal_summary(n[3], n[2], n[1]) + " / " + std::to_string(e.tests().size()));
        info(tr("Prologue keeps no money, garage or calendar", "序章版不包含金钱、车库与游戏天数", "序章版不包含金錢、車庫與遊戲天數", "プロローグには資金・ガレージ・日数がありません"), "");
    }
    void build_prologue_licenses() {
        link(tr("Every test", "全部考核", "全部考核", "すべての試験"), "",
             tr("One medal for all tests.", "将所有考核统一设为同一奖牌。", "將所有考核統一設為同一獎牌。", "全試験に同じメダルを設定します。"),
             [this] {
                 picker_.open(tr("Every test", "批量设置全部考核", "批次設定全部考核", "すべての試験"), medal_items(), 0, [this](int i) {
                     for (size_t k = 0; k < prologue_editor_->tests().size(); ++k) prologue_editor_->set_medal(k, 3 - i);
                     changed();
                 });
             });
        for (size_t k = 0; k < prologue_editor_->tests().size(); ++k) {
            const menu::PrologueSaveEditor::Test& t = prologue_editor_->tests()[k];
            std::vector<std::string> names;
            for (int m = 0; m < 4; ++m) names.push_back(medal_name(m) + (t.best == menu::kNoTime ? "" : ", " + time_text(t.best)));
            std::string hint;
            for (int m = 3; m >= 1; --m)
                if (t.limit[m]) hint += (hint.empty() ? "" : ", ") + medal_name(m) + " " + time_text(t.limit[m]);
            choice(t.name, names, t.medal, [this, k](int m) { prologue_editor_->set_medal(k, m); }, hint).accent = t.medal == 3;
        }
    }
};

} // namespace

std::unique_ptr<Screen> make_save_editor(App& app, const std::string& card) { return std::make_unique<SaveEditorScreen>(app, card); }

} // namespace gt4r
