// The Status page's transfer from an earlier game (menu/earlier_saves.h): which Gran Turismo 3 game (or Prologue game) Gran
// Turismo 4 takes the licenses and credits from, instead of a memory card's slot. GT3 Revisited's saves where it keeps them on
// this computer, a card's save folder or card image put in the data folder's memorycard/, or a file chosen: a GT3 Revisited
// save, a PS2 memory card image, a .psu or the game's data file. Nothing chosen: the game goes on as with no save.

#include "gt4r/app/app.h"
#include "gt4r/app/page.h"
#include "gt4r/app/screen_saves.h"
#include "gt4r/app/ui_lang.h"

#include "base/file.h"

#include <SDL3/SDL.h>

#include <ctime>
#include <cstdlib>
#include <memory>
#include <utility>

namespace gt4r {

namespace {

constexpr SDL_DialogFileFilter kFiles[] = {{"GT3 Revisited save, PS2 memory card or save", "sav;ps2;mcd;bin;psu;raw"}, {"All files", "*"}};

std::string grouped(s64 v) {
    std::string s = std::to_string(v);
    for (int at = int(s.size()) - 3; at > (s[0] == '-' ? 1 : 0); at -= 3) s.insert(size_t(at), ",");
    return s;
}
std::string date_text(std::time_t t) {
    char out[32] = "";
    if (const std::tm* tm = t ? std::localtime(&t) : nullptr) std::strftime(out, sizeof out, "%Y-%m-%d", tm);
    return out;
}

// What a save holds that the transfer looks at, in the player's words.
std::string holds(const save::EarlierGame& g, const std::string& region) {
    if (g.kind == save::EarlierGame::Kind::Prologue) {
        const int l = save::transferred_licenses(g, region);
        return std::string(tr("GT4 Prologue   ", "GT4 序章   ", "GT4 序章   ", "GT4プロローグ   ")) +
               (l == 2 ? tr("B and A licenses", "B 与 A 驾照", "B 與 A 駕照", "B・Aライセンス")
              : l == 1 ? tr("B license", "B 驾照", "B 駕照", "Bライセンス")
                       : tr("no B or A license", "无 B/A 驾照", "無 B/A 駕照", "B/Aライセンスなし"));
    }
    bool b = g.medals.size() >= 16, a = b;
    for (size_t k = 0; k < g.medals.size() && k < 16; ++k)
        if (g.medals[k] >= 0x80) (k < 8 ? b : a) = false;
    return "Cr. " + grouped(g.credits) + "   " +
           (b && a ? tr("B and A licenses", "B 与 A 驾照", "B 與 A 駕照", "B・Aライセンス")
          : b      ? tr("B license", "B 驾照", "B 駕照", "Bライセンス")
          : a      ? tr("A license", "A 驾照", "A 駕照", "Aライセンス")
                   : tr("no B or A license", "无 B/A 驾照", "無 B/A 駕照", "B/Aライセンスなし"));
}

class EarlierSavesScreen : public Screen {
public:
    EarlierSavesScreen(menu::TransferChoice choice, std::function<void(std::optional<save::EarlierGame>)> answer)
        : choice_(std::move(choice)), answer_(std::move(answer)) {}
    ~EarlierSavesScreen() override { give({}); } // (gone without a choice: none)

    void update(App& app, double) override {
        if (window_.waiting()) {
            std::string path, error;
            if (!window_.take(path, error)) return;
            if (!path.empty()) take_file(app, path);
            else if (!error.empty()) say(error, true);
            return;
        }
        build(app);
        rows_.update(app);
        if (go_) std::exchange(go_, {})();
        if (app.menu().pressed(PadButton::Triangle)) give({});
        if (given_) app.pop();
    }

    void render(App& app, Ui& ui) override {
        const bool prologue = choice_.prologue, gt3 = choice_.gt3;
        page_header(app, ui,
                    gt3 && prologue ? tr("EARLIER GAMES", "前作存档继承", "前作存檔繼承", "過去作データ引継ぎ")
                  : prologue        ? tr("GT4 PROLOGUE GAMES", "GT4 序章存档", "GT4 序章存檔", "GT4プロローグセーブ")
                                    : tr("GRAN TURISMO 3 GAMES", "GT3 存档继承", "GT3 存檔繼承", "GT3セーブ引継ぎ"),
                    tr("Transfer to Gran Turismo 4", "继承至《跑车浪漫旅 4》", "繼承至《跑車浪漫旅 4》", "GT4へ引継ぎ"),
                    tr("< Back to game", "< 返回游戏", "< 返回遊戲", "< ゲームへ戻る"));
        build(app);
        ui.text(24, 32,
                gt3 && prologue   ? tr("Choose the Gran Turismo 3 or GT4 Prologue game to transfer licenses from.", "请选择要继承驾照的 GT3 或 GT4 序章存档。", "請選擇要繼承駕照的 GT3 或 GT4 序章存檔。", "ライセンスを引き継ぐGT3またはGT4プロローグのセーブを選択してください。")
                : prologue        ? tr("Choose the GT4 Prologue game to transfer licenses from.", "请选择要继承驾照的 GT4 序章存档。", "請選擇要繼承駕照的 GT4 序章存檔。", "ライセンスを引き継ぐGT4プロローグのセーブを選択してください。")
                : choice_.licenses ? tr("Choose the Gran Turismo 3 game to transfer from.", "请选择要继承数据的 GT3 存档。", "請選擇要繼承資料的 GT3 存檔。", "引き継ぐGT3のセーブを選択してください。")
                                   : tr("Choose the Gran Turismo 3 game to transfer credits from.", "请选择要继承金币的 GT3 存档。", "請選擇要繼承金幣的 GT3 存檔。", "クレジットを引き継ぐGT3のセーブを選択してください。"),
                colors::kAccent);
        rows_.render(ui, {20, 46, ui.width() - 40, float(Ui::kHeight) - 46 - 66});
        std::string note = note_;
        if (window_.waiting()) note = tr("Choose a file in the window that opened.", "请在打开的窗口中选择文件。", "請在開啟的視窗中選擇檔案。", "開いたウィンドウでファイルを選択してください。");
        else if (note.empty() && gt3) {
            if (choice_.looked.empty()) note = tr("GT3 Revisited's games: Choose a file, then GT3 Revisited's saves folder.", "选择文件以导入 GT3 Revisited 存档。", "選擇檔案以匯入 GT3 Revisited 存檔。", "ファイルを選択してGT3セーブを読み込みます。");
            else if (choice_.found.empty()) note = std::string(tr("No GT3 Revisited game in ", "该目录未找到 GT3 存档：", "該目錄未找到 GT3 存檔：", "GT3セーブなし：")) + choice_.looked;
            else note = std::string(tr("GT3 Revisited's games: ", "已扫描目录：", "已掃描目錄：", "スキャン済み：")) + choice_.looked;
        }
        ui.text(24, Ui::kHeight - 58, Ui::clip(note, ui.width() - 48), bad_ ? colors::kBad : colors::kDim);
        ui.footer(rows_.hint() + tr("  {Triangle}: back to the game, nothing transferred", "  {Triangle}: 不继承并返回游戏", "  {Triangle}: 不繼承並返回遊戲", "  {Triangle}: 引き継がずに戻る"));
    }

private:
    void say(std::string text, bool bad = false) { note_ = std::move(text), bad_ = bad; }
    void give(std::optional<save::EarlierGame> g) {
        if (given_) return;
        given_ = true;
        if (answer_) answer_(std::move(g));
    }

    void build(App& app) {
        App* ap = &app;
        rows_.rows.clear();
        for (const save::EarlierGame& g : choice_.found) {
            std::string where = g.from + (g.current ? tr(", being played", "（当前使用）", "（目前使用）", "（使用中）") : "");
            if (const std::string d = date_text(g.when); !d.empty()) where += "   " + d;
            rows_.action(g.name + "   " + holds(g, choice_.region), where, tr("transfer from this game", "继承此存档", "繼承此存檔", "引き継ぐ"), [this, g] { go_ = [this, g] { give(g); }; });
        }
        rows_.action(tr("Choose a file", "从文件选择", "從檔案選擇", "ファイルを選択"),
                     choice_.prologue && choice_.gt3 ? tr("a GT3 Revisited save, a GT3 or GT4 Prologue PS2 card image or save", "GT3 / GT4 序章记忆卡镜像或存档文件", "GT3 / GT4 序章記憶卡映像或存檔檔案", "GT3 / GT4プロローグのセーブ・メモリーカード")
                   : choice_.prologue                ? tr("a GT4 Prologue PS2 card image or save", "GT4 序章 PS2 记忆卡镜像或存档", "GT4 序章 PS2 記憶卡映像或存檔", "GT4プロローグのPS2メモリーカード・セーブ")
                                                     : tr("a GT3 Revisited save, a PS2 memory card image or save", "GT3 存档或 PS2 记忆卡镜像", "GT3 存檔或 PS2 記憶卡映像", "GT3セーブ・PS2メモリーカード"),
                     tr("choose the file", "选择文件", "選擇檔案", "選択"),
                         [this, ap] { go_ = [this, ap] { window_.open_file(*ap, kFiles, SDL_arraysize(kFiles)); }; });
        rows_.action(tr("Back to the game", "返回游戏", "返回遊戲", "ゲームへ戻る"), tr("nothing transferred", "不继承", "不繼承", "引き継がない"), tr("back", "返回", "返回", "戻る"), [this] { go_ = [this] { give({}); }; });
        if (rows_.selected < 0) rows_.selected = 0;
    }

    void take_file(App&, const std::string& path) {
        const std::optional<Bytes> b = gt3r::read_host_file(path);
        if (!b) return say(std::string(tr("The file could not be read: ", "无法读取文件：", "無法讀取檔案：", "ファイルを読み込めませんでした：")) + path, true);
        std::string why;
        std::optional<save::EarlierGame> g = save::read_earlier_file(*b, path, choice_.region, &why, choice_.prologue);
        if (g && !choice_.gt3 && g->kind == save::EarlierGame::Kind::Gt3) g.reset(), why = tr("a Gran Turismo 3 game gives no licenses on this disc", "本版本光盘不支持从 GT3 继承驾照", "本版本光碟不支援從 GT3 繼承駕照", "このディスクではGT3からライセンスを引き継げません");
        if (!g) return say(std::string(choice_.prologue ? tr("Not a game to transfer from: ", "无法从此文件继承：", "無法從此檔案繼承：", "引継ぎ不可：") : tr("Not a Gran Turismo 3 game for this disc: ", "不是适用于本盘的 GT3 存档：", "不是適用於本盤的 GT3 存檔：", "対象外のGT3セーブ：")) + why + ".", true);
        give(std::move(g));
    }

    menu::TransferChoice choice_;
    std::function<void(std::optional<save::EarlierGame>)> answer_;
    PageRows rows_;
    FileWindow window_;
    std::function<void()> go_;
    std::string note_;
    bool bad_ = false, given_ = false;
};

} // namespace

std::unique_ptr<Screen> make_earlier_saves_screen(menu::TransferChoice choice, std::function<void(std::optional<save::EarlierGame>)> answer) {
    return std::make_unique<EarlierSavesScreen>(std::move(choice), std::move(answer));
}

std::string gt3r_data_dir() {
    std::string dir;
    if (const char* d = std::getenv("GT4R_GT3R_DIR")) {
        dir = d;
    } else {
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_EMSCRIPTEN)
        return {}; // (another app's own folder: its saves are chosen as files)
#elif defined(SDL_PLATFORM_WINDOWS)
        if (const char* appdata = std::getenv("APPDATA")) dir = std::string(appdata) + "\\GT3Revisited\\GT3Revisited\\";
#elif defined(SDL_PLATFORM_MACOS)
        if (const char* home = std::getenv("HOME")) dir = std::string(home) + "/Library/Application Support/GT3Revisited/GT3Revisited/";
#else
        if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) dir = std::string(xdg) + "/GT3Revisited/GT3Revisited/";
        else if (const char* home = std::getenv("HOME")) dir = std::string(home) + "/.local/share/GT3Revisited/GT3Revisited/";
#endif
    }
    return !dir.empty() && gt3r::host_is_directory(dir) ? dir : std::string();
}

} // namespace gt4r
