// The saved games: every game in the data folder (save/save_library.h) with its name and date; load one, start a new one, save the
// one being played, export one to a PlayStation 2 memory card image and import one, take one away. From the home screen, from the
// title's Save Game, and from Prologue's save and load items.

#include "gt4r/app/app.h"
#include "gt4r/app/page.h"
#include "gt4r/app/screen_saves.h"
#include "gt4r/app/ui_lang.h"

#include "base/file.h"
#include "base/log.h"
#include "gt4r/save/card_image.h"
#include "gt4r/save/save_library.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <ctime>
#include <memory>
#include <utility>

namespace gt4r {

namespace {

constexpr SDL_DialogFileFilter kCards[] = {{"PlayStation 2 memory card", "ps2;mcd;bin"}, {"All files", "*"}};

std::string date_text(std::time_t t) {
    char out[32] = "";
    if (const std::tm* tm = t ? std::localtime(&t) : nullptr) std::strftime(out, sizeof out, "%Y-%m-%d %H:%M", tm);
    return out;
}
std::string grouped(s64 v) {
    std::string s = std::to_string(v);
    for (int at = int(s.size()) - 3; at > 0; at -= 3) s.insert(size_t(at), ",");
    return s;
}

class SavesScreen : public Screen {
public:
    SavesScreen(App& app, SavesHooks hooks) : hooks_(std::move(hooks)) {
        prologue_ = app.disc() && app.disc()->info().game == Game::Prologue;
        libraries_ = std::make_unique<campaign::Libraries>(app.campaigns().libraries());
        library_ = std::make_unique<save::SaveLibrary>(libraries_->library(""));
        refresh_campaigns(app);
        list(app);
        if (!hooks_.message.empty()) say(hooks_.message, true);
    }

    bool landscape_ui() const override { return true; }
    void update(App& app, double) override {
        if (mods_seen_ != app.mods_generation()) refresh_campaigns(app);
        if (question_.open()) return question_.update(app);
        if (std::exchange(stale_, false)) list(app); // (back from the editor)
        if (window_.waiting()) {
            std::string path, error;
            if (!window_.take(path, error)) return;
            if (!path.empty()) take_file(app, path);
            else if (!error.empty()) say(error, true);
            return;
        }
        build(app);
        rows_.update(app);
        if (go_) {
            const std::function<void()> go = std::exchange(go_, {});
            note_.clear();
            go();
        }
        if (app.menu().pressed(PadButton::Triangle)) {
            note_.clear();
            if (campaign_ >= 0) rows_.selected = campaign_ + 1, campaign_ = -1;
            else if (picking_) picking_ = false, rows_.selected = first_game() - 2;
            else if (chosen_ >= 0) rows_.selected = first_game() + chosen_, chosen_ = -1;
            else app.pop();
        }
        if (closing_) app.pop();
    }

    void render(App& app, Ui& ui) override {
        build(app);
        const bool detail = chosen_ >= 0 && chosen_ < int(games_.size());
        std::string heading = tr("Saved games", "存档管理", "存檔管理", "セーブデータ");
        std::string hint = prologue_ ? tr("Gran Turismo 4 Prologue", "跑车浪漫旅 4 序章", "跑車浪漫旅 4 序章", "GT4 プロローグ") : "Gran Turismo 4";
        if (picking_) {
            heading = campaign_ < 0 ? std::string(tr("Choose a campaign", "选择生涯模式", "選擇生涯模式", "キャンペーンを選択")) : choices_[size_t(campaign_)].name;
            hint = tr("New game", "新建游戏", "新建遊戲", "ニューゲーム");
        } else if (detail) {
            const auto& g = games_[size_t(chosen_)];
            heading = g.name.empty() ? std::string(tr("Unnamed save", "未命名存档", "未命名存檔", "名称なしセーブ")) : g.name;
            hint = (g.campaign_id.empty() ? "" : g.campaign_name + "   ") + date_text(g.when);
        }
        page_header(app, ui, heading, hint,
                    !detail && !picking_ && hooks_.start ? tr("Back to game", "返回游戏", "返回遊戲", "ゲームへ戻る")
                                                         : tr("Back", "返回", "返回", "戻る"));
        auto area = gt3r::menu_body(ui);
        if (window_.waiting()) area = gt3r::menu_message(ui, area, tr("Choose a file in the system picker.", "请在文件选择窗口中选择文件。", "請在檔案選擇視窗中選擇檔案。", "開いたウィンドウでファイルを選択してください。"));
        else if (!note_.empty()) area = gt3r::menu_message(ui, area, note_, bad_);
        else if (games_.empty() && !detail && !picking_)
            area = gt3r::menu_message(ui, area,
                prologue_ ? tr("Start a School lesson to create your first save.", "暂无存档：完成驾驶学院首关后会自动创建。", "暫無存檔：完成駕駛學院首關後會自動建立。", "セーブデータなし：スクール進行時に作成されます。")
                          : tr("Start GT Mode to create your first save.", "暂无存档：进入 GT 生涯模式后会自动创建。", "暫無存檔：進入 GT 生涯模式後會自動建立。", "セーブデータなし：GTモード開始時に作成されます。"));
        rows_.render(ui, area);
        ui.footer(rows_.hint() + (detail ? tr("   {Triangle} Back to list", "   {Triangle} 返回列表", "   {Triangle} 返回列表", "   {Triangle} 一覧へ戻る")
                                         : tr("   {Triangle} Back", "   {Triangle} 返回", "   {Triangle} 返回", "   {Triangle} 戻る")));
        if (question_.open()) question_.render(ui);
    }

private:
    void preview(App& app, size_t index) {
        campaign_ = int(index), rows_.selected = 0;
        const auto& m = choices_[index];
        unavailable_ = m.problem;
        preview_.reset();
        if (unavailable_.empty()) preview_ = app.campaigns().find(m.id, unavailable_);
        if (!unavailable_.empty()) say(unavailable_, true);
    }
    void refresh_campaigns(App& app) {
        mods_seen_ = app.mods_generation();
        const auto root = campaign_ < 0 ? std::string() : choices_[size_t(campaign_)].root;
        choices_ = app.campaigns().installed();
        if (campaign_ < 0) return;
        note_.clear();
        for (size_t i = 0; i < choices_.size(); ++i)
            if (choices_[i].root == root) return preview(app, i);
        campaign_ = -1, rows_.selected = 0;
        preview_.reset();
        say("Campaign removed. Choose another campaign.", true);
    }
    void list(App& app) {
        games_.clear();
        try {
            if (db::SpecDb* db = app.db()) games_ = libraries_->games(save::database_codes(*db));
            if (!hooks_.active_card.empty())
                for (auto& g : games_) g.current = g.card == hooks_.active_card;
        } catch (const std::exception& e) {
            say(e.what(), true);
        }
        if (chosen_ >= int(games_.size())) chosen_ = -1;
    }
    void say(std::string text, bool bad = false) { note_ = std::move(text), bad_ = bad; }
    int first_game() const { return (hooks_.save_now ? 1 : 0) + 2; }

    void start(App& app, const std::string& id, const std::string& card = {}) {
        std::string error;
        auto launch = app.campaigns().prepare(id, card, card.empty(), error);
        if (!launch) return say(error, true);
        if (hooks_.start) {
            error = hooks_.start(std::move(*launch));
            if (!error.empty()) return say(error, true);
            closing_ = true;
        } else {
            if (!card.empty() && !libraries_->select(id, card)) return say("Could not update the selected save. Check your save folder.", true);
            chosen_ = campaign_ = -1, picking_ = false, rows_.selected = 0, stale_ = true;
            app.push(make_career_screen(app, std::move(*launch)));
        }
    }

    // The page's rows as they are now; what one does is done after the rows' own turn (go_).
    void build(App& app) {
        App* ap = &app;
        rows_.rows.clear();
        const auto row = [this](std::string label, std::string value, std::string hint, std::function<void()> what) {
            rows_.action(std::move(label), std::move(value), std::move(hint), [this, what = std::move(what)] { go_ = what; });
        };
        if (picking_ && campaign_ < 0) {
            row(tr("Original GT Mode", "原版 GT 生涯模式", "原版 GT 生涯模式", "オリジナル GTモード"), libraries_->disc().key, tr("start", "开始", "開始", "開始"), [this, ap] { start(*ap, ""); });
            for (size_t i = 0; i < choices_.size(); ++i) {
                const auto& m = choices_[i];
                row(m.name, m.problem.empty() ? m.author + "   " + m.version : std::string(tr("Unavailable", "不可用", "不可用", "利用不可")), tr("details", "详情", "詳情", "詳細"), [this, ap, i] {
                    preview(*ap, i);
                });
            }
            return;
        }
        if (picking_) {
            const auto& m = choices_[size_t(campaign_)];
            row(tr("Start new game", "开始新游戏", "開始新遊戲", "ニューゲーム開始"), unavailable_.empty() ? tr("New slot", "新槽位", "新槽位", "新規スロット") : tr("Unavailable", "不可用", "不可用", "利用不可"), tr("start", "开始", "開始", "開始"), [this, ap, m] {
                if (!unavailable_.empty()) return say(unavailable_, true);
                start(*ap, m.id);
            });
            if (preview_) {
                rows_.info("RetroAchievements", tr("Off for custom campaigns", "自定义生涯下已关闭", "自訂生涯下已關閉", "カスタムキャンペーンでは無効"));
                rows_.info(tr("Events", "赛事数", "賽事數", "イベント数"), std::to_string(preview_->events.size()));
                if (preview_->rules.credits) rows_.info(tr("Starting credits", "初始资金", "初始資金", "初期所持金"), grouped(*preview_->rules.credits));
            }
            if (!m.description.empty()) rows_.info(tr("About", "简介", "簡介", "概要"), m.description);
            if (!m.author.empty()) rows_.info(tr("Author", "作者", "作者", "作者"), m.author);
            rows_.info(tr("Version", "版本", "版本", "バージョン"), m.version);
            rows_.info(tr("Disc", "适用光盘", "適用光碟", "対応ディスク"), campaign::join(m.discs, " or "));
            for (const auto& pack : m.mods) rows_.info(tr("Requires mod", "依赖 Mod", "依賴 Mod", "必要Mod"), pack);
            for (const auto& parent : m.parents) rows_.info(tr("Requires campaign", "依赖生涯", "依賴生涯", "必要キャンペーン"), parent);
            for (const auto& paint : m.liveries) rows_.info(tr("Requires livery", "依赖涂装", "依賴塗裝", "必要リバリー"), paint);
            if (preview_)
                for (const auto& warning : preview_->notices) rows_.info(tr("Warning", "警告", "警告", "警告"), warning.message);
            return;
        }
        if (chosen_ >= 0 && chosen_ < int(games_.size())) {
            const auto g = games_[size_t(chosen_)];
            if (g.readable || !g.campaign_id.empty())
                row(hooks_.start ? tr("Load", "读取存档", "讀取存檔", "ロード") : tr("Load save", "读取存档", "讀取存檔", "ロード"),
                    g.current ? tr("Active", "使用中", "使用中", "使用中") : "",
                    tr("play", "开始", "開始", "プレイ"), [this, g, ap] { start(*ap, g.campaign_id, g.card); });
            if (!g.campaign_id.empty()) rows_.info("RetroAchievements", tr("Off for custom campaigns", "自定义生涯下已关闭", "自訂生涯下已關閉", "カスタムキャンペーンでは無効"));
            if (g.campaign_id.empty())
                row(tr("Export PS2 card image", "导出为 PS2 记忆卡", "匯出為 PS2 記憶卡", "PS2メモリーカードへ書出"),
                    "", tr("choose file", "选择位置", "選擇位置", "保存先を選択"), [this, g, ap] {
                from_ = g.card;
                ask(*ap, true, (g.name.empty() ? std::string("GT4") : g.name) + ".ps2");
            });
            // (Not while a game runs: it saves by itself.)
            if (g.campaign_id.empty() && g.readable && !hooks_.start) row(tr("Edit", "修改此存档", "修改此存檔", "セーブを編集"), "", tr("open editor", "打开编辑器", "開啟編輯器", "エディターを開く"), [this, g, ap] { ap->push(make_save_editor(*ap, g.card)), stale_ = true; });
            row(tr("Delete", "删除存档", "刪除存檔", "削除"), "", tr("delete", "删除", "刪除", "削除"), [this, g] {
                if (g.current && hooks_.start) return say(tr("Load another save before deleting the current one.", "无法删除当前正在使用的存档，请先切换其他存档。", "無法刪除目前正在使用的存檔，請先切換其他存檔。", "プレイ中のセーブは削除できません。別データ読込後に削除してください。"), true);
                const auto name = g.name.empty() ? std::string(tr("Unnamed save", "未命名存档", "未命名存檔", "名称なしセーブ")) : g.name;
                question_.ask(tr("Delete saved game?", "删除此存档？", "刪除此存檔？", "セーブデータを削除しますか？"),
                              {name + "   " + date_text(g.when), tr("This cannot be undone.", "此操作无法撤销。", "此操作無法復原。", "この操作は元に戻せません。")},
                              tr("Delete", "删除", "刪除", "削除"), tr("Cancel", "取消", "取消", "キャンセル"), [this, g] {
                    auto lib = libraries_->library(g.campaign_id);
                    if (!lib.remove(g.card)) return say(std::string(tr("Could not delete save ", "无法删除存档：", "無法刪除存檔：", "削除できませんでした：")) + g.card, true);
                    if (g.current && !g.campaign_id.empty() && lib.cards().empty()) libraries_->remember("");
                    say(tr("Save deleted.", "存档已删除。", "存檔已刪除。", "セーブデータを削除しました。"));
                    chosen_ = -1;
                    rows_.selected = 0;
                    stale_ = true;
                });
            });
            return;
        }
        if (hooks_.save_now)
            row(tr("Save now", "立即保存", "立即儲存", "今すぐセーブ"), "", tr("save", "保存", "儲存", "セーブ"), [this] {
                const std::string why = hooks_.save_now();
                if (why.empty()) say(tr("The game has been saved.", "存档已保存。", "存檔已儲存。", "セーブしました。")), stale_ = true;
                else say(why, true);
            });
        row(tr("New game", "新建独立存档", "建立獨立存檔", "新規セーブ作成"), tr("New slot", "新槽位", "新槽位", "新規スロット"), tr("start", "新建", "建立", "開始"), [this, ap] {
            if (choices_.empty()) start(*ap, "");
            else picking_ = true, rows_.selected = 0;
        });
        row(tr("Import PS2 card image", "从 PS2 记忆卡镜像导入", "從 PS2 記憶卡映像匯入", "PS2メモリーカードから読込"), "", tr("choose file", "选择文件", "選擇檔案", "ファイル選択"), [this, ap] { ask(*ap, false, {}); });
        for (size_t i = 0; i < games_.size(); ++i) {
            const auto& g = games_[i];
            std::string label = g.readable ? (g.name.empty() ? std::string(tr("(no name)", "（未命名）", "（未命名）", "（無名）")) : g.name) : std::string(tr("(cannot be read)", "（无法读取）", "（無法讀取）", "（読込不可）"));
            if (g.readable && !prologue_)
                label += "   Cr. " + grouped(g.money) + tr("   day ", "   第 ", "   第 ", "   ") + std::to_string(g.day) + tr("   ", " 天   ", " 天   ", "日目   ") + tr_count(g.cars, "car", "cars", "辆车", "輛車", "台");
            if (!g.campaign_id.empty()) label = g.campaign_name + "   /   " + label;
            row(label, (g.current ? std::string(tr("Active   ", "使用中   ", "使用中   ", "使用中   ")) : std::string()) + date_text(g.when), tr("open", "操作", "操作", "開く"), [this, i] { chosen_ = int(i), rows_.selected = 0; });
        }
    }

    // A file to write or read, chosen in the system's window.
    void ask(App& app, bool write, const std::string& name) {
        writing_ = write;
        if (write) window_.save_file(app, kCards, SDL_arraysize(kCards), name);
        else window_.open_file(app, kCards, SDL_arraysize(kCards));
    }

    void take_file(App& app, const std::string& path) {
        if (writing_) {
            std::string why;
            const Bytes image = save::export_card(from_, std::nullopt, &why, library_->product());
            if (image.empty()) return say(std::string(tr("Not exported: ", "导出失败：", "匯出失敗：", "書出失敗：")) + why, true);
            // (Through the engine's host files: a path, or what Android's picker gives, a content:// address.)
            if (gt3r::write_host_file(path, image)) say(std::string(tr("Exported as ", "已导出至：", "已匯出至：", "書出完了：")) + path);
            else say(std::string(tr("The file could not be written: ", "无法写入文件：", "無法寫入檔案：", "ファイルに書き込めませんでした：")) + path, true);
            return;
        }
        const Bytes image = gt3r::read_host_file(path).value_or(Bytes{});
        const std::string card = library_->new_card();
        const save::CardImageResult r = save::import_card(image, card, library_->product());
        if (r.ok) say(tr("Imported: it is in the list.", "导入成功，已添加到列表。", "匯入成功，已新增至列表。", "インポート完了。一覧に追加しました。"));
        else if (std::find(r.folders.begin(), r.folders.end(), "BASCUS-97102GAMEDATA") != r.folders.end() && !prologue_)
            say(tr("Not imported: it holds a Gran Turismo 3 game. Its licenses and credits are transferred on Gran Turismo mode's Game Status page (Start).",
                   "未导入：这是 GT3 存档，请在 GT 生涯状态页按 + 键继承 GT3 驾照与金币。",
                   "未匯入：這是 GT3 存檔，請在 GT 生涯狀態頁按 + 鍵繼承 GT3 駕照與金幣。",
                   "未読込：GT3セーブです。GTモードのステータス画面で引き継げます。"), true);
        else say(std::string(tr("Not imported: ", "导入失败：", "匯入失敗：", "読込失敗：")) + (r.message.empty() ? std::string(tr("the file is no memory card image.", "文件不是有效的 PS2 记忆卡镜像。", "檔案不是有效的 PS2 記憶卡映像。", "有効なPS2メモリーカードではありません。")) : r.message), true);
        list(app);
    }

    SavesHooks hooks_;
    bool prologue_ = false, closing_ = false, writing_ = false, stale_ = false, bad_ = false;
    std::unique_ptr<save::SaveLibrary> library_;
    std::unique_ptr<campaign::Libraries> libraries_;
    std::vector<campaign::Slot> games_;
    std::vector<campaign::Manifest> choices_;
    u32 mods_seen_ = 0;
    bool picking_ = false;
    int campaign_ = -1;
    std::string unavailable_;
    std::shared_ptr<const campaign::Resolved> preview_;
    FileWindow window_;
    std::string note_, from_;
    PageRows rows_;
    PageQuestion question_;
    std::function<void()> go_;
    int chosen_ = -1;
};

} // namespace

std::unique_ptr<Screen> make_saves_screen(App& app, SavesHooks hooks) { return std::make_unique<SavesScreen>(app, std::move(hooks)); }

} // namespace gt4r
