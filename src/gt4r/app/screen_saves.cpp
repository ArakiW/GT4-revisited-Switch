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
        std::string dir = app.games_dir();
        while (!dir.empty() && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
        library_ = std::make_unique<save::SaveLibrary>(dir, app.disc() ? app.disc()->info().product : std::string("BASCUS-97328"));
        list(app);
    }

    void update(App& app, double) override {
        if (std::exchange(stale_, false)) list(app); // (back from the editor)
        if (window_.waiting()) {
            std::string path, error;
            if (!window_.take(path, error)) return;
            if (!path.empty()) take_file(app, path);
            else if (!error.empty()) say(error, true);
            return;
        }
        build(app);
        const int before = rows_.selected;
        rows_.update(app);
        if (rows_.selected != before) sure_ = false;
        if (go_) {
            const std::function<void()> go = std::exchange(go_, {});
            note_.clear();
            go();
            if (!closing_) list(app);
        }
        if (app.menu().pressed(PadButton::Triangle)) {
            sure_ = false;
            if (chosen_ >= 0) rows_.selected = first_game() + chosen_, chosen_ = -1;
            else app.pop();
        }
        if (closing_) app.pop();
    }

    void render(App& app, Ui& ui) override {
        // (Opened from the game's pages, the title's Save Game: Triangle on the list goes back to them.)
        page_header(app, ui, tr("SAVED GAMES", "存档管理", "存檔管理", "セーブデータ"),
                    prologue_ ? tr("Gran Turismo 4 Prologue", "跑车浪漫旅 4 序章", "跑車浪漫旅 4 序章", "GT4 プロローグ") : "Gran Turismo 4",
                    chosen_ < 0 && hooks_.load ? tr("< Back to game", "< 返回游戏", "< 返回遊戲", "< ゲームへ戻る")
                                               : tr("< Back", "< 返回", "< 返回", "< 戻る"));
        build(app);
        if (chosen_ >= 0 && chosen_ < int(games_.size())) {
            const save::SavedGame& g = games_[size_t(chosen_)];
            ui.text(24, 32, (g.name.empty() ? std::string(tr("(no name)", "（未命名）", "（未命名）", "（無名）")) : g.name) + "   " + date_text(g.when), colors::kAccent);
        }
        rows_.render(ui, {20, 46, ui.width() - 40, float(Ui::kHeight) - 46 - 66});
        if (window_.waiting()) ui.text(24, Ui::kHeight - 58, tr("Choose a file in the window that opened.", "请在文件选择窗口中选择文件。", "請在檔案選擇視窗中選擇檔案。", "開いたウィンドウでファイルを選択してください。"), colors::kText);
        else if (!note_.empty()) ui.text(24, Ui::kHeight - 58, Ui::clip(note_, ui.width() - 48), bad_ ? colors::kBad : colors::kText);
        else if (games_.empty() && chosen_ < 0)
            ui.text(24, Ui::kHeight - 58,
                    prologue_ ? tr("No game is saved yet: the first progress in the School makes one.", "暂无存档：完成驾驶学院首关后会自动创建。", "暫無存檔：完成駕駛學院首關後會自動建立。", "セーブデータなし：スクール進行時に作成されます。")
                              : tr("No game is saved yet: Gran Turismo mode starts one.", "暂无存档：进入 GT 生涯模式后会自动创建。", "暫無存檔：進入 GT 生涯模式後會自動建立。", "セーブデータなし：GTモード開始時に作成されます。"),
                    colors::kDim);
        ui.footer(rows_.hint() + (chosen_ >= 0 ? tr("  {Triangle}: back to the list", "  {Triangle}: 返回列表", "  {Triangle}: 返回列表", "  {Triangle}: 一覧へ戻る")
                                               : tr("  {Triangle}: back", "  {Triangle}: 返回", "  {Triangle}: 返回", "  {Triangle}: 戻る")));
    }

private:
    void list(App& app) {
        games_.clear();
        try {
            if (db::SpecDb* db = app.db()) games_ = library_->games(save::database_codes(*db));
        } catch (const std::exception& e) {
            say(e.what(), true);
        }
        if (chosen_ >= int(games_.size())) chosen_ = -1;
    }
    void say(std::string text, bool bad = false) { note_ = std::move(text), bad_ = bad; }
    int first_game() const { return (hooks_.save_now ? 1 : 0) + 2; }

    // The page's rows as they are now; what one does is done after the rows' own turn (go_).
    void build(App& app) {
        App* ap = &app;
        rows_.rows.clear();
        const auto row = [this](std::string label, std::string value, std::string hint, std::function<void()> what) {
            rows_.action(std::move(label), std::move(value), std::move(hint), [this, what = std::move(what)] { go_ = what; });
        };
        if (chosen_ >= 0 && chosen_ < int(games_.size())) {
            const save::SavedGame g = games_[size_t(chosen_)];
            if (g.readable)
                row(hooks_.load ? tr("Load", "读取存档", "讀取存檔", "ロード") : tr("Play this game", "使用此存档启动", "使用此存檔啟動", "このセーブで遊ぶ"),
                    g.current ? tr("the game being played", "当前使用中", "目前使用中", "現在使用中") : "",
                    tr("play", "开始", "開始", "プレイ"), [this, g, ap] {
                    if (hooks_.load) hooks_.load(g.card), closing_ = true;
                    else if (library_->set_current(g.card)) chosen_ = -1, rows_.selected = 0, stale_ = true, ap->push(make_game_screen(*ap)); // (the game from power on, with this one)
                    else say(tr("The choice could not be kept in the save folder.", "无法在存档目录保存当前选择。", "無法在存檔目錄儲存目前選擇。", "選択をセーブフォルダに保存できませんでした。"), true);
                });
            row(tr("Export to PS2", "导出为 PS2 记忆卡", "匯出為 PS2 記憶卡", "PS2メモリーカードへ書出"),
                tr("a memory card image", "生成 .ps2 镜像（兼容 PCSX2）", "產生 .ps2 映像（相容 PCSX2）", "メモリーカードイメージ (.ps2)"),
                tr("choose the file", "选择保存位置", "選擇儲存位置", "保存先を選択"), [this, g, ap] {
                from_ = g.card;
                ask(*ap, true, (g.name.empty() ? std::string("GT4") : g.name) + ".ps2");
            });
            // (Not while a game runs: it saves by itself.)
            if (g.readable && !hooks_.load) row(tr("Edit", "修改此存档", "修改此存檔", "セーブを編集"), tr("the save editor", "打开存档修改器", "開啟存檔修改器", "セーブエディター"), tr("open", "打开", "開啟", "開く"), [this, g, ap] { ap->push(make_save_editor(*ap, g.card)), stale_ = true; });
            row(sure_ ? tr("Delete: press again to delete this game", "再次确认：永久删除此存档", "再次確認：永久刪除此存檔", "削除確認：もう一度押すと削除")
                      : tr("Delete", "删除存档", "刪除存檔", "削除"),
                "", tr("delete", "删除", "刪除", "削除"), [this, g] {
                if (!sure_) return void(sure_ = true);
                sure_ = false;
                if (g.current && hooks_.load) say(tr("The game being played cannot be deleted: load another first.", "无法删除当前正在使用的存档，请先切换其他存档。", "無法刪除目前正在使用的存檔，請先切換其他存檔。", "プレイ中のセーブは削除できません。別データ読込後に削除してください。"), true);
                else if (library_->remove(g.card)) say(tr("Deleted.", "已删除。", "已刪除。", "削除しました。")), chosen_ = -1, rows_.selected = 0;
                else say(std::string(tr("The game could not be deleted: ", "无法删除存档：", "無法刪除存檔：", "削除できませんでした：")) + g.card, true);
            });
            row(tr("Back", "返回", "返回", "戻る"), "", tr("back to the list", "返回列表", "返回列表", "一覧へ戻る"), [this] { rows_.selected = first_game() + chosen_, chosen_ = -1; });
            return;
        }
        if (hooks_.save_now)
            row(tr("Save now", "立即保存", "立即儲存", "今すぐセーブ"), "", tr("save", "保存", "儲存", "セーブ"), [this] {
                const std::string why = hooks_.save_now();
                if (why.empty()) say(tr("The game has been saved.", "存档已保存。", "存檔已儲存。", "セーブしました。"));
                else say(why, true);
            });
        row(tr("New game", "新建独立存档", "建立獨立存檔", "新規セーブ作成"), tr("the games below stay", "保留下方原有存档", "保留下方原有存檔", "既存データは残ります"), tr("start", "新建", "建立", "開始"), [this, ap] {
            if (hooks_.new_game) hooks_.new_game(library_->new_card()), closing_ = true;
            else ap->push(make_game_screen(*ap, library_->new_card()));
        });
        row(tr("Import from a PS2 memory card image", "从 PS2 记忆卡镜像导入", "從 PS2 記憶卡映像匯入", "PS2メモリーカードから読込"), "", tr("choose the file", "选择文件", "選擇檔案", "ファイル選択"), [this, ap] { ask(*ap, false, {}); });
        for (size_t i = 0; i < games_.size(); ++i) {
            const save::SavedGame& g = games_[i];
            std::string label = g.readable ? (g.name.empty() ? std::string(tr("(no name)", "（未命名）", "（未命名）", "（無名）")) : g.name) : std::string(tr("(cannot be read)", "（无法读取）", "（無法讀取）", "（読込不可）"));
            if (g.readable && !prologue_)
                label += "   Cr. " + grouped(g.money) + tr("   day ", "   第 ", "   第 ", "   ") + std::to_string(g.day) + tr("   ", " 天   ", " 天   ", "日目   ") + tr_count(g.cars, "car", "cars", "辆车", "輛車", "台");
            row(label, (g.current ? std::string(tr("being played   ", "当前使用   ", "目前使用   ", "使用中   ")) : std::string()) + date_text(g.when), tr("open", "操作", "操作", "開く"), [this, i] { chosen_ = int(i), rows_.selected = 0; });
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
    bool prologue_ = false, closing_ = false, sure_ = false, writing_ = false, stale_ = false, bad_ = false;
    std::unique_ptr<save::SaveLibrary> library_;
    std::vector<save::SavedGame> games_;
    FileWindow window_;
    std::string note_, from_;
    PageRows rows_;
    std::function<void()> go_;
    int chosen_ = -1;
};

} // namespace

std::unique_ptr<Screen> make_saves_screen(App& app, SavesHooks hooks) { return std::make_unique<SavesScreen>(app, std::move(hooks)); }

} // namespace gt4r
