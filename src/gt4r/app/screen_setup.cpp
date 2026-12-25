// The first screen without a disc: asks for the player's own disc image, offers the ones opened
// before or discovered in the data folder, and lets the player choose the menu language.

#include "gt4r/app/app.h"
#include "gt4r/app/page.h"
#include "gt4r/app/ui_lang.h"
#include "gt4r/platform/memory.h"

#include "base/file.h"
#include "platform/render_scale.h"
#include "gt4r_version.h"

namespace gt4r {

namespace {

// iOS apps do not quit themselves (the app switcher closes them): Triangle does nothing on this page there.
#if defined(SDL_PLATFORM_IOS)
constexpr bool kCanQuit = false;
#else
constexpr bool kCanQuit = true;
#endif


class SetupScreen : public Screen {
public:
    bool menu_input_any_device() const override { return true; }

    void update(App& app, double) override {
        if (!known_) rescan(app);
        build(app);
        if (kCanQuit && app.menu().pressed(PadButton::Triangle)) app.quit();
        else rows_.update(app);
        build(app);
    }

    void render(App& app, Ui& ui) override {
        ui.header("GT4 REVISITED", GT4R_VERSION);
        float y = 52;
        ui.text_center(y, tr("Choose your Gran Turismo 4 disc image (.iso or .chd).",
                             "请选择您的《跑车浪漫旅 4》光盘镜像（.iso / .chd / FAT32 分卷）。",
                             "請選擇您的《跑車浪漫旅 4》光碟映像（.iso / .chd / FAT32 分卷）。",
                             "グランツーリスモ4のディスクイメージ（.iso / .chd / 分割ISO）を選択してください。"),
                       colors::kText);
#if defined(SDL_PLATFORM_SWITCH)
        ui.text_center(y + 14, tr("Place .iso, .chd, or FAT32 split (.iso.00/.01) files in sdmc:/switch/gt4r/.",
                                  "请将 .iso、.chd 或 FAT32 分卷（.iso.00/.01）放入 sdmc:/switch/gt4r/ 目录。",
                                  "請將 .iso、.chd 或 FAT32 分卷（.iso.00/.01）放入 sdmc:/switch/gt4r/ 目錄。",
                                  ".iso / .chd / FAT32分割（.iso.00/.01）を sdmc:/switch/gt4r/ に配置してください。"),
                       colors::kDim);
#else
        ui.text_center(y + 14,
                       gt3r::platform::is_mobile()
                           ? tr("It can be on this device, a memory card or a USB drive.",
                                "可存放在本机存储、存储卡或 U 盘中。",
                                "可存放在本機儲存空間、記憶卡或 USB 隨身碟中。",
                                "本体ストレージ、メモリカード、またはUSBドライブから読み込めます。")
                           : tr("You can also drop the file on this window.",
                                "您也可以直接将镜像文件拖放到此窗口。",
                                "您也可以直接將映像檔拖放到此視窗。",
                                "このウィンドウにファイルをドラッグ＆ドロップすることもできます。"),
                       colors::kDim);
#endif
        ui.text_center(y + 30, tr("Nothing is copied from the disc: the game's files are read from the image as they are needed.",
                                  "不会复制光盘内容：游戏文件将直接按需从镜像读取。",
                                  "不會複製光碟內容：遊戲檔案將直接按需從映像檔讀取。",
                                  "ディスクはコピーされず、必要なファイルだけがイメージから直接読み込まれます。"),
                       colors::kDim);
        y += 48;
        if (app.missing_switch_dlc1()) {
            const std::string dlc_warn = tr(
                "MISSING REQUIRED DATAPACK (DLC1): Please install 02_GT4R_v0.2.1_DataPack_DLC1.nsp on your Switch, then relaunch.",
                "缺少必装数据包 DLC1！请用 DBI / Tinfoil / Awoo / Goldleaf 安装 02_GT4R_v0.2.1_DataPack_DLC1.nsp 后重新启动游戏。",
                "缺少必裝資料包 DLC1！請用 DBI / Tinfoil / Awoo / Goldleaf 安裝 02_GT4R_v0.2.1_DataPack_DLC1.nsp 後重新啟動遊戲。",
                "必須データパック DLC1 が未インストールです。02_GT4R_v0.2.1_DataPack_DLC1.nsp をインストールしてから再起動してください。");
            for (const std::string& line : Ui::wrap(dlc_warn, 480)) ui.text_center(y, line, colors::kBad), y += 12;
            y += 4;
        }
        if (platform::is_low_memory_applet()) {
            const platform::MemoryInfo mem = platform::memory_info();
            const std::string mb = std::to_string(mem.available / (1024 * 1024));
            const std::string warn =
                ui_lang() == UiLang::ZhCn ? "警告：当前处于相册低内存模式（" + mb + " MB），请安装 gt4r.nsp 或按住 R 打开游戏以获完整 3.28 GB 内存。"
              : ui_lang() == UiLang::ZhTw ? "警告：目前處於相簿低記憶體模式（" + mb + " MB），請安裝 gt4r.nsp 或按住 R 開啟遊戲以取得完整 3.28 GB 記憶體。"
              : ui_lang() == UiLang::Ja   ? "警告：アプレット低メモリモード（" + mb + " MB）で起動中です。gt4r.nsp または R長押し起動を推奨します。"
                                          : "LOW RAM APPLET MODE (" + mb + " MB): Install gt4r.nsp or hold R on any game for full 3.28 GB RAM.";
            for (const std::string& line : Ui::wrap(warn, 480)) ui.text_center(y, line, colors::kBad), y += 12;
            y += 4;
        }
        if (!status_.empty()) {
            for (const std::string& line : Ui::wrap(status_, 440)) ui.text_center(y, line, colors::kGood), y += 12;
            y += 2;
        }
        if (!app.last_error().empty() &&
            !(app.missing_switch_dlc1() && app.last_error().find("DLC1") != std::string::npos)) {
            for (const std::string& line : Ui::wrap(app.last_error(), 440)) ui.text_center(y, line, colors::kBad), y += 12;
        }
        rows_.render(ui, {100, y + 6, 440, std::max(85.0f, 336.0f - (y + 6))});
        ui.footer(kCanQuit ? tr("{Cross}: choose  {Left/Right}: language  {Triangle}: quit",
                                "{Cross}: 选择  {Left/Right}: 切换语言  {Triangle}: 退出",
                                "{Cross}: 選擇  {Left/Right}: 切換語言  {Triangle}: 結束",
                                "{Cross}: 決定  {Left/Right}: 言語切替  {Triangle}: 終了")
                           : tr("{Cross}: choose  {Left/Right}: language",
                                "{Cross}: 选择  {Left/Right}: 切换语言",
                                "{Cross}: 選擇  {Left/Right}: 切換語言",
                                "{Cross}: 決定  {Left/Right}: 言語切替"));
    }

private:
    void rescan(App& app) {
        known_ = true;
        discs_.clear();
        auto add_unique = [&](const std::string& p) {
            for (const std::string& e : discs_)
                if (gt3r::platform::same_disc_path(e, p)) return;
            discs_.push_back(p);
        };
        for (const std::string& p : app.recent_discs())
            if (p.find("://") != std::string::npos || gt3r::disc_image_exists(p)) add_unique(p);
        for (const std::string& p : app.folder_discs()) add_unique(p);
    }

    void build(App& app) {
        App* a = &app;
        rows_.rows.clear();
        rows_.choice(tr("Language", "语言 / Language", "語言 / Language", "言語 / Language"),
                     {"English", "简体中文", "繁體中文", "日本語"},
                     static_cast<size_t>(app.language()),
                     [a](size_t i) { a->set_language(static_cast<UiLang>(i)); });
#if defined(SDL_PLATFORM_SWITCH)
        rows_.action(tr("Rescan disc folder", "重新扫描光盘目录", "重新掃描光碟目錄", "ディスクフォルダを再スキャン"),
                     app.data_dir(),
                     tr("rescan", "重新扫描", "重新掃描", "再スキャン"),
                     [this, a] {
                         rescan(*a);
                         const size_t n = discs_.size();
                         status_ = ui_lang() == UiLang::ZhCn ? "已扫描目录，找到 " + std::to_string(n) + " 个光盘镜像。"
                                 : ui_lang() == UiLang::ZhTw ? "已掃描目錄，找到 " + std::to_string(n) + " 個光碟映像。"
                                 : ui_lang() == UiLang::Ja   ? "スキャン完了：" + std::to_string(n) + " 件のディスクイメージを検出しました。"
                                                             : "Scanned folder: found " + std::to_string(n) + (n == 1 ? " disc image." : " disc images.");
                     });
#else
        rows_.action(tr("Choose a disc image", "选择光盘镜像", "選擇光碟映像", "ディスクイメージを選択"),
                     "",
                     tr("choose", "选择", "選擇", "選択"),
                     [a] { a->show_open_dialog(); });
#endif
        for (const std::string& p : discs_) {
            const auto record = app.disc_record(p);
            const std::string note = record ? record->description
                                            : std::string(tr("found in folder", "目录内发现", "目錄內發現", "フォルダ内で検出"));
            rows_.action(gt3r::platform::disc_file_name(p), note, tr("open", "打开", "開啟", "開く"), [a, p] { a->request_disc(p); });
        }
    }
    PageRows rows_;
    std::vector<std::string> discs_;
    std::string status_;
    bool known_ = false;
};

} // namespace

std::unique_ptr<Screen> make_setup_screen() { return std::make_unique<SetupScreen>(); }

} // namespace gt4r
