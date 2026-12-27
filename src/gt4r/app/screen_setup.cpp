// The first screen without a disc: asks for the player's own disc image, offers the ones opened
// before or discovered in the data folder, and lets the player choose the menu language.

#include "gt4r/app/app.h"
#include "gt4r/app/ui_lang.h"
#include "gt4r/platform/memory.h"
#include "app/launcher.h"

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
    SetupScreen() {
        chooser_.can_quit = kCanQuit;
        chooser_.title = "GT4 Revisited";
        chooser_.game = "Gran Turismo 4";
        chooser_.version = "v" GT4R_VERSION;
    }

    bool landscape_ui() const override { return true; }
    bool menu_input_any_device() const override { return true; }

    void cancel_contact() override { chooser_.cancel(); }

    void update(App& app, double dt) override {
        if (!known_) {
            known_ = true;
            chooser_.discs.clear();
            auto add_unique = [&](const std::string& p) {
                for (const auto& d : chooser_.discs)
                    if (gt3r::platform::same_disc_path(d.path, p)) return;
                const auto record = app.disc_record(p);
                std::string release = record ? gt3r::platform::disc_record_label(*record) : "";
                if (release.empty()) {
                    if (auto desc = Disc::peek_packed_description(p)) release = *desc;
                    else release = tr("found in folder", "目录内发现", "目錄內發現", "フォルダ内で検出");
                }
                chooser_.discs.push_back({p, gt3r::platform::disc_file_name(p), std::move(release)});
            };
            for (const std::string& p : app.recent_discs())
                if (p.find("://") != std::string::npos || gt3r::disc_image_exists(p)) add_unique(p);
            for (const std::string& p : app.folder_discs()) add_unique(p);
        }
        const int i = chooser_.update(app.menu(), app.pointer(), dt);
        if (i == gt3r::DiscChooser::kQuit) app.quit();
        else if (i == gt3r::DiscChooser::kBrowse) app.show_open_dialog();
        else if (i >= 0) app.request_disc(chooser_.discs[size_t(i)].path);
    }

    void render(App& app, Ui& ui) override {
        std::string err;
        auto append = [&](const std::string& s) {
            if (s.empty()) return;
            if (!err.empty()) err += "  ";
            err += s;
        };
        if (app.missing_switch_dlc1()) {
            append(tr("MISSING REQUIRED DATAPACK (DLC1): Please install 02_GT4R_v0.2.1_DataPack_DLC1.nsp on your Switch, then relaunch.",
                      "缺少必装数据包 DLC1！请用 DBI / Tinfoil / Awoo / Goldleaf 安装 02_GT4R_v0.2.1_DataPack_DLC1.nsp 后重新启动游戏。",
                      "缺少必裝資料包 DLC1！請用 DBI / Tinfoil / Awoo / Goldleaf 安裝 02_GT4R_v0.2.1_DataPack_DLC1.nsp 後重新啟動遊戲。",
                      "必須データパック DLC1 が未インストールです。02_GT4R_v0.2.1_DataPack_DLC1.nsp をインストールしてから再起動してください。"));
        }
        if (platform::is_low_memory_applet()) {
            const platform::MemoryInfo mem = platform::memory_info();
            const std::string mb = std::to_string(mem.available / (1024 * 1024));
            append(ui_lang() == UiLang::ZhCn ? "警告：当前处于相册低内存模式（" + mb + " MB），请安装 gt4r.nsp 或按住 R 打开游戏以获完整 3.28 GB 内存。"
                 : ui_lang() == UiLang::ZhTw ? "警告：目前處於相簿低記憶體模式（" + mb + " MB），請安裝 gt4r.nsp 或按住 R 開啟遊戲以取得完整 3.28 GB 記憶體。"
                 : ui_lang() == UiLang::Ja   ? "警告：アプレット低メモリモード（" + mb + " MB）で起動中です。gt4r.nsp または R長押し起動を推奨します。"
                                             : "LOW RAM APPLET MODE (" + mb + " MB): Install gt4r.nsp or hold R on any game for full 3.28 GB RAM.");
        }
        if (!app.last_error().empty() &&
            !(app.missing_switch_dlc1() && app.last_error().find("DLC1") != std::string::npos))
            append(app.last_error());
        chooser_.error = std::move(err);
        chooser_.render(ui);
    }

private:
    gt3r::DiscChooser chooser_;
    bool known_ = false;
};

} // namespace

std::unique_ptr<Screen> make_setup_screen() { return std::make_unique<SetupScreen>(); }

} // namespace gt4r
