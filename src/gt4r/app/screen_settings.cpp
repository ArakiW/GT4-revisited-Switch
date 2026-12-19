// The app's settings: the display, the sound, the controls, the discs and saved games, the mods. The game's own Options keep the
// game's own settings (volumes, units, the race display, the picture, the aids, the button configurations). Kept in config.ini and
// applied at once, except where a row says when.

#include "gt4r/app/app.h"
#include "gt4r/app/ui_lang.h"
#include "gt4r/app/car_picker.h"
#include "gt4r/formats/db/mod_cars.h"
#include "gt4r/formats/db/mod_events.h"
#include "gt4r/formats/db/mod_makers.h"
#include "gt4r/app/app_identity.h"
#include "platform/device_test_process.h"
#include "gt4r/app/online.h"
#include "gt4r/app/screen_saves.h"
#include "gt4r/app/settings_vr.h"
#include "gt4r/app/page.h"
#include "gt4r/app/presence.h"
#include "gt4r/app/text_field.h"
#include "gt4r/app/updates.h"
#include "gt4r/app/texture_dump.h"
#include "gt4r/input/player_controls.h"
#include "gt4r/settings/mod_files.h"
#include "formats/pcsx2_textures.h"
#include "race/custom_cameras.h"

#include "base/file.h"
#include "base/log.h"
#include "base/log_file.h"
#include "gt3r_version.h"
#include "gt4r_version.h"
#include "platform/document_tree.h"
#include "platform/music_folder.h"
#include "platform/render_scale.h"
#include "platform/user_files.h"
#include "vfs/mod_archive.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <thread>

namespace gt4r {

namespace {

namespace fs = std::filesystem;
using gt3r::UiRect;
using Pointer = gt3r::PointerInput::Action;

constexpr SDL_DialogFileFilter kZipFilters[] = {{"Mods (.zip)", "zip"}, {"All files", "*"}};
constexpr SDL_DialogFileFilter kCameraFilters[] = {{"Cameras (.ini)", "ini"}, {"All files", "*"}};

std::string count_text(size_t n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); }

// Reading a mod's archive and unpacking it, off the app's thread.
class InstallJob {
public:
    enum class Stage { Reading, Planned, Installing, Done, Failed };
    InstallJob(std::string path, std::string mods_dir, std::string staging) : mods_dir_(std::move(mods_dir)), staging_(std::move(staging)) {
        thread_ = std::thread([this, path = std::move(path)] {
            zip_ = gt3r::ZipArchive::open(path, &error_);
            if (zip_) plan_ = gt3r::plan_mod_install(*zip_, gt3r::platform::picked_file_name(path), mods_dir_, &error_);
            stage_.store(plan_ ? Stage::Planned : Stage::Failed, std::memory_order_release);
        });
    }
    ~InstallJob() {
        if (thread_.joinable()) thread_.join();
    }
    void install() {
        thread_.join();
        stage_ = Stage::Installing;
        thread_ = std::thread([this] {
            const bool ok = gt3r::install_mod_archive(*zip_, *plan_, mods_dir_, staging_, &progress_, &error_);
            stage_.store(ok ? Stage::Done : Stage::Failed, std::memory_order_release);
        });
    }
    Stage stage() const { return stage_.load(std::memory_order_acquire); }
    const gt3r::ModArchivePlan& plan() const { return *plan_; } // from Planned on
    const std::string& error() const { return error_; }         // once Failed
    float progress() const {
        const u64 total = progress_.total;
        return total ? float(double(progress_.done) / double(total)) : 0.0f;
    }

private:
    std::string mods_dir_, staging_, error_;
    std::atomic<Stage> stage_{Stage::Reading};
    std::thread thread_;
    std::unique_ptr<gt3r::ZipArchive> zip_;
    std::optional<gt3r::ModArchivePlan> plan_;
    gt3r::ModInstallProgress progress_;
};

class SettingsScreen : public Screen {
public:
    enum Page { kDisplay, kAudio, kControls, kViews, kDisc, kMods, kPages };
    static_assert(int(kDisplay) == kDisplayPage && int(kMods) == kModsPage && int(kDisc) == kDiscPage);

    SettingsScreen(App& app, int page, std::string install) : scripted_(app.scripted()), page_(std::clamp(page, 0, int(kPages) - 1)), install_(std::move(install)) {}

    bool menu_input_any_device() const override { return true; }
    // (nothing is taken in while a job reads the disc or the mods)
    bool takes_dropped_file(const std::string& path) const override { return dump_.running() || job_ || is_zip(path); }
    static bool is_zip(const std::string& path) { return path.size() > 4 && gt3r::to_lower(path.substr(path.size() - 4)) == ".zip"; }

    void on_event(App& app, const SDL_Event& e) override {
        if (name_field_.active()) return name_field_.event(e);
        if (e.type == SDL_EVENT_DROP_FILE && e.drop.data && is_zip(e.drop.data)) install(app, e.drop.data);
        // (back from a file manager: what was copied in or taken away)
        if (e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) look_again_ = true;
    }

    void update(App& app, double) override {
        if (!install_.empty()) {
            const std::string path = std::move(install_);
            install_.clear();
            install(app, path);
        }
        poll(app);
        poll_music_pick(app);
        poll_save_pick(app);
        poll_camera_file(app);
        if (name_field_.active()) return name_camera(app);
        if (look_again_ && !job_ && !dump_.running()) {
            look_again_ = false;
            discs_known_ = false;
            if (page_ == kMods) app.rescan_mods();
            if (page_ == kAudio) app.follow_music_folder(true); // (songs copied in meanwhile)
        }
        if (question_.open()) return question_.update(app);
        if (job_ && job_->stage() != InstallJob::Stage::Planned) return; // (unpacking: it waits)
        const MenuInput& m = app.menu();
        // (a benchmark run from here that ends with a result: its results page)
        const bool bench_running = app.device_test_status().running;
        if (bench_running_ && !bench_running && app.device_test_result()) open_bench_results();
        bench_running_ = bench_running;
        if (dump_.running()) {
            if (m.pressed(PadButton::Triangle)) dump_.cancel();
            return;
        }
        build(app);
        if (!sub_page()) // (a sub-page: its own page, no tabs)
            for (const Pointer& a : app.pointer()) {
                if (a.kind != Pointer::Kind::Click) continue;
                for (int i = 0; i < kPages; ++i)
                    if (tabs_[i].contains(a.x, a.y)) return turn_to(app, i);
            }
        if (m.pressed(PadButton::Triangle)) {
            back(app);
            return build(app); // (the page it came back to, drawn this frame)
        }
        if (!sub_page() && (m.pressed(PadButton::L1) || m.pressed(PadButton::R1)))
            return turn_to(app, (page_ + (m.pressed(PadButton::R1) ? 1 : kPages - 1)) % kPages);
        if (on_tabs_) {
            if (m.horizontal()) return turn_to(app, (page_ + m.horizontal() + kPages) % kPages, true);
            if (m.vertical() > 0 || m.pressed(PadButton::Cross)) on_tabs_ = false;
            return;
        }
        const PageRows::Done done = rows_.update(app);
        if (done.above && !sub_page()) on_tabs_ = true;
        build(app);
    }

    void render(App& app, Ui& ui) override {
        if (name_field_.keyboard_open()) {
            page_header(app, ui, tr("SETTINGS", "系统设置", "系統設定", "設定"), tr("The camera's name", "视角名称", "視角名字", "カメラ名"));
            return name_field_.draw(ui);
        }
        const char* tab_names[kPages] = {
            tr("Display", "画面显示", "畫面顯示", "表示"),
            tr("Audio", "音频音效", "音訊音效", "サウンド"),
            tr("Controls", "按键控制", "按鍵控制", "操作"),
            tr("Views & replays", "视角回放", "視角重播", "視点・リプレイ"),
            tr("Disc & saves", "光盘与存档", "光碟與存檔", "ディスク・セーブ"),
            tr("Mods", "画质包/Mod", "畫質包/Mod", "Mod"),
        };
        const bool sub = sub_page();
        if (sub) { // a sub-page: its name in the title, back to its tab, and no tabs
            page_header(app, ui, std::string(tr("SETTINGS", "系统设置", "系統設定", "設定")) + "  >  " + page_title_, "", std::string("< ") + tab_names[page_]);
            for (gt3r::UiRect& t : tabs_) t = {};
        } else {
            page_header(app, ui, tr("SETTINGS", "系统设置", "系統設定", "設定"), "GT4 Revisited " GT4R_VERSION);
            float x = 20;
            for (int i = 0; i < kPages; ++i) {
                tabs_[i] = {x, 25, ui.tab_width(tab_names[i]), 17};
                ui.tab(x, 25, 17, tab_names[i], i == page_, on_tabs_ && i == page_);
                x += tabs_[i].w + 6;
            }
        }
        if (page_ == kMods && mod_.empty() && app.vfs() && app.vfs()->mods().empty())
            ui.text(30, 150, tr("No mods are installed.", "尚未安装任何 Mod / 画质包。", "尚未安裝任何 Mod / 畫質包。", "Mod はインストールされていません。"), colors::kDim);
        rows_.render(ui, sub ? gt3r::UiRect{20, 28, 600, 17 * 17 + 1} : gt3r::UiRect{20, 48, 600, 17 * 16 + 1}, !on_tabs_);
        if (name_field_.active()) ui.text(24, 327, Ui::elide(std::string(tr("Type its name, then Enter: ", "输入名称后按回车：", "輸入名字後按 Enter：", "名前を入力してEnter：")) + name_field_.text + "_", 590), colors::kAccent);
        else if (!message_.empty()) ui.text(24, 327, Ui::elide(message_, 590), message_bad_ ? colors::kBad : colors::kGood);
        std::string hint = on_tabs_ ? std::string(tr("{Left/Right}: page", "{Left/Right}: 切换分页", "{Left/Right}: 切換分頁", "{Left/Right}: ページ切替")) : rows_.hint();
        hint += (hint.empty() ? "" : "  ") + (sub ? std::string(tr("{Triangle}: back to ", "{Triangle}: 返回 ", "{Triangle}: 返回 ", "{Triangle}: 戻る: ")) + tab_names[page_]
                                                  : std::string(on_tabs_ ? "" : tr("{L1} {R1}: page  ", "{L1} {R1}: 切换分页  ", "{L1} {R1}: 切換分頁  ", "{L1} {R1}: ページ切替  ")) + tr("{Triangle}: back", "{Triangle}: 返回", "{Triangle}: 返回", "{Triangle}: 戻る"));
        ui.footer(hint);
        if (job_ && (job_->stage() == InstallJob::Stage::Reading || job_->stage() == InstallJob::Stage::Installing)) work(ui, job_->stage() == InstallJob::Stage::Reading ? tr("Reading the archive", "正在读取压缩包", "正在讀取壓縮檔", "アーカイブを読込中") : tr("Installing", "正在安装", "正在安裝", "インストール中"), job_->progress());
        if (dump_.running()) work(ui, std::string(tr("Saving the textures (", "正在导出贴图 (", "正在匯出貼圖 (", "テクスチャを保存中 (")) + std::to_string(dump_.saved()) + ")", dump_.progress(), tr("{Triangle}: stop", "{Triangle}: 停止", "{Triangle}: 停止", "{Triangle}: 中止"));
        if (question_.open()) question_.render(ui);
    }

private:
    static constexpr const char* kNames[kPages] = {"Display", "Audio", "Controls", "Views & replays", "Disc & saves", "Mods"};

    // A sub-page (a camera's, the song list, the benchmark's results, a mod's): its own page under its tab, back one step to it.
    bool sub_page() const {
        return (page_ == kViews && camera_page_) || (page_ == kAudio && song_list_) || (page_ == kDisplay && bench_results_) ||
               (page_ == kMods && !mod_.empty());
    }

    void turn_to(App& app, int page, bool keep_tabs = false) {
        if (page == page_) return;
        stop_preview(app);
        page_ = page, mod_.clear(), message_.clear(), song_list_ = false, bench_results_ = false, camera_page_ = 0;
        rows_.selected = 0, rows_.scroll.first = 0;
        on_tabs_ = keep_tabs;
        look_again_ = page == kMods || page == kDisc;
    }
    void back(App& app) {
        if (camera_page_) { // a camera's page: back to the list, at it
            select_camera_ = std::exchange(camera_page_, 0);
            return;
        }
        if (song_list_) { // (back at its row)
            song_list_ = false, rows_.selected = 0, rows_.scroll.first = 0, select_label_ = kSongListRow;
            return;
        }
        if (bench_results_) {
            bench_results_ = false, rows_.selected = 0, rows_.scroll.first = 0, select_label_ = kBenchRow;
            return;
        }
        if (!mod_.empty()) {
            mod_.clear(), message_.clear();
            rows_.selected = list_row_, rows_.scroll.first = list_first_;
            return;
        }
        stop_preview(app);
        app.pop();
    }
    void say(std::string text, bool bad = false) { message_ = std::move(text), message_bad_ = bad; }

    static void work(Ui& ui, const std::string& what, float done, const char* hint = nullptr) {
        ui.fill(0, 0, ui.width(), ui.height(), Color{0, 0, 0, 170});
        ui.fill_round(170, 150, 300, 60, 6, colors::kPanel);
        ui.text_center(162, what, colors::kText);
        ui.bar(190, 182, 260, 6, done, colors::kAccent);
        if (hint) ui.text_center(194, hint, colors::kDim);
    }

    void build(App& app) {
        rows_.rows.clear();
        page_title_.clear();
        pages(app);
        if (select_label_.empty()) return;
        for (size_t i = 0; i < rows_.rows.size(); ++i) // (back from a sub-page: the row that opened it)
            if (rows_.rows[i].label == select_label_) rows_.selected = int(i), rows_.scroll.keep(int(i), int(rows_.rows.size()), 16);
        select_label_.clear();
    }
    void pages(App& app) {
        switch (page_) {
        case kDisplay:
            if (bench_results_) return bench_results(app);
            return display(app), vr_display_rows(app, rows_); // (a headset's build: its rows first)
        case kAudio: return song_list_ ? song_list(app) : audio(app);
        case kControls: return controls(app);
        case kViews: return views(app);
        case kDisc: return disc(app);
        default: return mod_.empty() ? mods(app) : mod(app);
        }
    }

    // --- Display ---

    void display(App& app) {
        App* a = &app;
        const settings::Video v = app.video();
        const auto set = [a](auto&& change) {
            settings::Video n = a->video();
            change(n);
            a->set_video(n);
        };
        if (!gt3r::platform::is_mobile()) // (phones and tablets: always the whole screen)
            rows_.choice(tr("Screen", "显示模式", "顯示模式", "画面モード"),
                         {tr("Window", "窗口", "視窗", "ウィンドウ"), tr("Full screen", "全屏", "全螢幕", "フルスクリーン")},
                         v.fullscreen, [set](size_t i) { set([&](auto& n) { n.fullscreen = i == 1; }); });
        {
            using gt3r::platform::Aspect;
            static constexpr Aspect kShapes[] = {Aspect::Fill, Aspect::Wide, Aspect::Classic};
            const size_t at = v.aspect == Aspect::Wide ? 1 : v.aspect == Aspect::Classic ? 2 : 0;
            rows_.choice(tr("Aspect ratio", "画面比例", "畫面比例", "アスペクト比"),
                         {tr("Fill the screen", "铺满屏幕", "填滿螢幕", "画面に合わせる"), "16:9", "4:3"}, at, [set](size_t i) { set([&](auto& n) { n.aspect = kShapes[std::min<size_t>(i, 2)]; }); });
            // (Side by side needs a picture of 16:9 or wider: at 4:3 the halves are one above the other.)
            PageRow& r = rows_.choice(tr("Two-player split", "双人分屏", "雙人分割畫面", "2P画面分割"),
                                      {tr("Top and bottom", "上下分屏", "上下分割", "上下分割"), tr("Side by side", "左右分屏", "左右分割", "左右分割")}, v.split_side_by_side,
                                      [set](size_t i) { set([&](auto& n) { n.split_side_by_side = i == 1; }); });
            if (v.split_side_by_side && v.aspect == Aspect::Classic) r.tag = tr("top and bottom at 4:3", "4:3 时强制上下", "4:3 時強制上下", "4:3時は上下分割");
        }
        // (for mods drawn for a TV that stretches the console's 4:3 picture to 16:9: their pictures drawn narrow, each drawn wider)
        {
            using settings::Stretch;
            static constexpr Stretch kWays[] = {Stretch::Automatic, Stretch::On, Stretch::Off};
            const size_t at = v.stretch_16_9 == Stretch::On ? 1 : v.stretch_16_9 == Stretch::Off ? 2 : 0;
            // (Automatic: on while an enabled mod has pictures drawn narrow for a TV that stretches the console's picture)
            const std::string automatic = app.stretches_16_9() && v.stretch_16_9 == Stretch::Automatic
                                              ? tr("Automatic, on for your mods", "自动（已为 Mod 开启）", "自動（已為 Mod 開啟）", "自動（Mod用にオン）")
                                              : tr("Automatic", "自动", "自動", "自動");
            rows_.choice(tr("Stretch images to 16:9", "图片拉伸至 16:9", "圖片拉伸至 16:9", "画像を16:9に引き伸ばす"),
                         {automatic, tr("On", "开启", "開啟", "オン"), tr("Off", "关闭", "關閉", "オフ")}, at, [set](size_t i) { set([&](auto& n) { n.stretch_16_9 = kWays[std::min<size_t>(i, 2)]; }); });
        }
        rows_.choice(tr("VSync", "垂直同步", "垂直同步", "垂直同期 (VSync)"),
                     {tr("Lowest input delay", "关闭（最低延迟）", "關閉（最低延遲）", "オフ（低遅延）"), tr("No tearing", "开启（防撕裂）", "開啟（防撕裂）", "オン（ティアリング防止）")},
                     v.vsync, [set](size_t i) { set([&](auto& n) { n.vsync = i == 1; }); });
        {
            const double hz = app.refresh_rate(), rate = settings::limited_rate(hz, true);
            const std::string all = hz > 0 ? std::string(tr("The display's, ", "跟随屏幕 (", "跟隨螢幕 (", "ディスプレイ同期 (")) + std::to_string(int(std::lround(hz))) + " fps" + (ui_lang() == UiLang::En ? "" : ")")
                                           : std::string(tr("The display's", "跟随屏幕", "跟隨螢幕", "ディスプレイ同期"));
            const std::string less = rate > 0 ? std::to_string(int(std::lround(rate))) + " fps" : hz > 0 ? all : "60 fps";
            PageRow& r = rows_.choice(tr("Frame rate", "帧率上限", "幀率上限", "フレームレート"), {all, less}, v.limit_60fps, [set](size_t i) { set([&](auto& n) { n.limit_60fps = i == 1; }); });
            if (hz > 0 && rate <= 0) r.enabled = false, r.value = all;
        }
        rows_.choice(tr("Frame rate counter", "帧率显示 (FPS)", "幀率顯示 (FPS)", "FPSカウンター"),
                     {tr("Hidden", "隐藏", "隱藏", "非表示"), tr("Shown", "显示", "顯示", "表示")}, v.show_fps, [set](size_t i) { set([&](auto& n) { n.show_fps = i == 1; }); });
        rows_.slider(tr("Gamma", "伽马亮度", "伽瑪亮度", "ガンマ"), v.gamma, gt3r::render::kGammaMin, gt3r::render::kGammaMax, gt3r::render::kGammaStep,
                     [](float g) {
                         char b[32];
                         std::snprintf(b, sizeof b, gt3r::render::gamma_changes(g) ? "%.2f" : "%.2f (1.00)", double(g));
                         return std::string(b);
                     },
                     [set](float g) { set([&](auto& n) { n.gamma = gt3r::render::gamma_changes(g) ? g : 1.0f; }); });
        PageRow& gamma = rows_.rows.back();
        gamma.other = [set] { set([](auto& n) { n.gamma = 1.0f; }); }, gamma.other_hint = tr("reset", "重置", "重設", "リセット");
        gamma.enabled = app.gpu() != nullptr;

        // The device test (app/device_test.cpp): what Automatic means on this device for anti-aliasing, tire smoke, car detail
        // and the 3D resolution, measured in a copy of the game.
        if (gt3r::platform::device_test_available()) {
            const App::DeviceTestStatus t = app.device_test_status();
            const std::string value = t.running ? "Running" : t.done ? "Done" : t.failed ? "Failed" : "";
            const bool results = app.device_test_result() != nullptr;
            PageRow& r = rows_.action(kBenchRow, value, results ? "results" : "run", [this, &app, results] {
                if (results) open_bench_results();
                else app.start_device_test();
            });
            r.enabled = app.gpu() != nullptr && app.disc() && !t.running;
        }
        const std::vector<int> levels = app.gpu() ? app.gpu()->msaa_levels() : std::vector<int>{1, 2, 4, 8};
        const int in_use = app.gpu() ? app.gpu()->msaa() : v.msaa;
        std::vector<std::string> names;
        size_t at = 0;
        for (size_t i = 0; i < levels.size(); ++i) {
            names.push_back(levels[i] > 1 ? std::to_string(levels[i]) + "x MSAA" : std::string(tr("None", "关闭", "關閉", "なし")));
            if (in_use >= levels[i]) at = i;
        }
        rows_.choice(tr("Anti-aliasing", "抗锯齿 (MSAA)", "抗鋸齒 (MSAA)", "アンチエイリアス"), names, at, [set, levels](size_t i) { set([&](auto& n) { n.msaa = levels[i]; }); }).enabled = app.gpu() != nullptr;
        static constexpr int kAniso[] = {1, 2, 4, 8, 16};
        const int aniso = app.gpu() ? app.gpu()->anisotropy() : v.anisotropy;
        at = 0;
        for (size_t i = 0; i < 5; ++i)
            if (aniso >= kAniso[i]) at = i;
        rows_.choice(tr("Anisotropic filtering", "各向异性过滤", "各向異性過濾", "異方性フィルタリング"), {tr("None", "关闭", "關閉", "なし"), "2x", "4x", "8x", "16x"}, at, [set](size_t i) { set([&](auto& n) { n.anisotropy = kAniso[i]; }); }).enabled =
            app.gpu() && app.gpu()->anisotropy_supported();
        rows_.choice(tr("Texture compression", "贴图压缩 (BC/ASTC)", "貼圖壓縮 (BC/ASTC)", "テクスチャ圧縮"),
                     {tr("Off", "关闭", "關閉", "オフ"), tr("On", "开启", "開啟", "オン")}, v.texture_compression,
                     [set](size_t i) { set([&](auto& n) { n.texture_compression = i == 1; }); })
            .enabled = app.gpu() && app.gpu()->texture_compression_supported();
        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(app.window(), &pw, &ph);
        const float automatic = gt3r::platform::auto_render_scale(pw, ph, gt3r::platform::is_mobile());
        const std::vector<settings::Resolution> sizes = settings::resolutions(automatic, v.dynamic_resolution ? std::max(automatic, gt3r::platform::dynamic_ceiling(pw, ph)) : automatic,
                                                                              gt3r::platform::supersample_limit(float(pw), float(ph)));
        names.clear();
        for (const settings::Resolution& r : sizes) names.push_back(r.name);
        rows_.choice(tr("3D resolution", "3D 渲染分辨率", "3D 渲染解析度", "3D解像度"), names, settings::resolution_index(sizes, v.render_scale), [set, sizes](size_t i) { set([&](auto& n) { n.render_scale = sizes[i].scale; }); }).enabled = app.gpu() != nullptr;
        std::string lowered = tr("Lowered when the GPU is too slow", "开启（稳锁 60 FPS）", "開啟（穩鎖 60 FPS）", "オン（60fps維持）");
        if (const auto* d = app.dynamic_scale()) lowered += " (" + settings::percent(d->scale()) + ")";
        rows_.choice(tr("Dynamic resolution", "动态分辨率", "動態解析度", "動的解像度"), {tr("Never lowered", "关闭", "關閉", "オフ"), lowered}, v.dynamic_resolution, [set](size_t i) { set([&](auto& n) { n.dynamic_resolution = i == 1; }); }).enabled = app.gpu() != nullptr;
        // The tire smoke on the courses whose data divides its picture: at the view's size (Full), or a quarter of its width and
        // height (Reduced).
        const std::string smoke_auto = settings::smaller_smoke(settings::SmokePicture::Automatic, gt3r::platform::is_mobile())
                                           ? tr("Automatic (Reduced)", "自动（性能）", "自動（效能）", "自動（軽量）")
                                           : tr("Automatic (Full)", "自动（完整）", "自動（完整）", "自動（高画質）");
        rows_.choice(tr("Tire smoke quality", "轮胎烟雾画质", "輪胎煙霧畫質", "タイヤ煙品質"),
                     {smoke_auto, tr("Full", "完整", "完整", "高画質"), tr("Reduced", "性能（推荐）", "效能（推薦）", "軽量（推奨）")}, size_t(v.smoke_picture),
                     [set](size_t i) { set([&](auto& n) { n.smoke_picture = settings::SmokePicture(i); }); })
            .enabled = app.gpu() != nullptr;
        // The cars' reflections weighted per pixel or per triangle (render/car_reflections.h): the Automatic choice names what it
        // draws here, the tag what Per pixel draws where that is not per pixel now.
        {
            const bool mobile = gt3r::platform::is_mobile();
            const bool stencil = app.gpu() && app.gpu()->stencil(), supported = app.gpu() && app.gpu()->stencil_supported();
            PageRow& r = rows_.choice(tr("Car reflection method", "车身反射计算", "車身反射計算", "車体反射方式"),
                                      gt3r::render::car_reflections_choices(mobile, stencil, supported), size_t(v.car_reflections),
                                      [set](size_t i) { set([&](auto& n) { n.car_reflections = settings::CarReflections(i); }); });
            r.enabled = app.gpu() != nullptr;
            if (const std::string note = gt3r::render::car_reflections_note(v.car_reflections, mobile, stencil, supported); !note.empty()) r.tag = note;
        }
        // The course's solid scenery drawn grouped (less GPU and driver time on phones and tablets) or in the game's order.
        rows_.choice(tr("Scenery draw order", "场景绘制排序", "場景渲染排序", "背景描画順"),
                     {gt3r::platform::is_mobile() ? tr("Automatic (grouped)", "自动（分组）", "自動（分組）", "自動（グループ）")
                                                  : tr("Automatic (game's order)", "自动（原版顺序）", "自動（原版順序）", "自動（ゲーム順）"),
                      tr("Grouped", "分组优化（推荐）", "分組優化（推薦）", "グループ化（推奨）"),
                      tr("Game's order", "原版顺序", "原版順序", "ゲーム順")},
                     size_t(v.scenery_sort), [set](size_t i) { set([&](auto& n) { n.scenery_sort = settings::ScenerySort(i); }); })
            .enabled = app.gpu() != nullptr;
        rows_.choice(tr("Cars and prizes in menus", "菜单车辆清晰度", "選單車輛清晰度", "メニュー内3D解像度"),
                     {tr("640x448, as the console's", "原版 640x448", "原版 640x448", "オリジナル (640x448)"), tr("The 3D resolution", "跟随 3D 分辨率", "跟隨 3D 解析度", "3D解像度に合わせる")},
                     v.sharp_menu_models, [set](size_t i) { set([&](auto& n) { n.sharp_menu_models = i == 1; }); }).enabled = app.gpu() != nullptr;
        // The car pages' floor reflection, stage shadow and Arcade backdrop: at the page's size with anti-aliasing (Enhanced), or
        // at most 640x480 without it, the console's size and look (Original).
        const std::string stage_auto = settings::smaller_menu_car_stage(settings::MenuCarStage::Automatic, gt3r::platform::is_mobile())
                                           ? tr("Automatic (Original)", "自动（原版）", "自動（原版）", "自動（オリジナル）")
                                           : tr("Automatic (Enhanced)", "自动（增强）", "自動（增強）", "自動（高品質）");
        rows_.choice(tr("Menu car reflections", "菜单展台倒影", "選單展台倒影", "メニュー車体反射"),
                     {stage_auto, tr("Enhanced", "增强", "增強", "高品質"), tr("Original", "原版（推荐）", "原版（推薦）", "オリジナル（推奨）")}, size_t(v.menu_car_stage),
                     [set](size_t i) { set([&](auto& n) { n.menu_car_stage = settings::MenuCarStage(i); }); })
            .enabled = app.gpu() != nullptr;

        rows_.choice(tr("Car detail in races", "比赛车辆细节", "比賽車輛細節", "レース車両ディテール"),
                     {tr("Original", "原版（推荐）", "原版（推薦）", "オリジナル（推奨）"), tr("High", "高", "高", "高"), tr("Full", "最高", "最高", "最高")}, size_t(v.car_detail),
                     [set](size_t i) { set([&](auto& n) { n.car_detail = settings::CarDetail(i); }); });
        rows_.choice(tr("Generate LODs for mod cars", "Mod 车辆自动生成 LOD", "Mod 車輛自動生成 LOD", "Mod車両のLOD自動生成"),
                     {tr("Off", "关闭", "關閉", "オフ"), tr("On", "开启", "開啟", "オン")}, v.generate_mod_lods,
                     [set](size_t i) { set([&](auto& n) { n.generate_mod_lods = i == 1; }); });
        rows_.choice(tr("Draw distance in races", "比赛赛道视距", "比賽賽道視距", "コース描画距離"),
                     {tr("Original", "原版（推荐）", "原版（推薦）", "オリジナル（推奨）"), tr("Unlimited", "无限制", "無限制", "無制限")}, size_t(v.draw_distance),
                     [set](size_t i) { set([&](auto& n) { n.draw_distance = settings::DrawDistance(i); }); });
        rows_.choice(tr("Showroom wheels in races", "比赛展厅轮毂模型", "比賽展廳輪圈模型", "レース中ショールームホイール"),
                     {tr("Off", "关闭（推荐）", "關閉（推薦）", "オフ（推奨）"), tr("On", "开启", "開啟", "オン")}, v.showroom_wheels, [set](size_t i) { set([&](auto& n) { n.showroom_wheels = i == 1; }); });
        {
            const bool active_vk = app.gpu() != nullptr && app.gpu()->cinema_supported();
            const bool chosen_non_vk = v.gpu == settings::Gpu::Gles || v.gpu == settings::Gpu::GlesDriver || v.gpu == settings::Gpu::Off;
            const bool cinema_ok = active_vk && !chosen_non_vk;
            const std::string note = !active_vk ? tr("needs Vulkan or Metal", "需 Vulkan/Metal", "需 Vulkan/Metal", "Vulkan/Metal必須")
                                   : chosen_non_vk ? tr("not on OpenGL ES", "OpenGL ES 不可用", "OpenGL ES 不可用", "GLES非対応")
                                   : "";
            // (without the player's own value: the performance benchmark's for this device, else the default)
            const std::string ls_auto = app.device_value("lighting_shading").value_or("original");
            const std::string rt_auto = app.device_value("ray_tracing").value_or("off");
            config_row(app, tr("Lighting & shading", "光照与着色", "光照與著色", "ライティング"), "video", "lighting_shading",
                       {{"original", tr("Original", "原版", "原版", "オリジナル")},
                        {"hdr", tr("HDR & bloom", "HDR 与泛光", "HDR 與泛光", "HDR・ブルーム")},
                        {"full", tr("Full", "完整增强", "完整增強", "フル")}}, ls_auto.c_str());
            PageRow& ls = rows_.rows.back();
            ls.enabled = cinema_ok;
            if (!note.empty()) ls.tag = note;
            const bool full_ls = app.effect_settings().use_full_lighting();
            config_row(app, tr("Ray tracing", "光线追踪", "光線追踪", "レイトレーシング"), "video", "ray_tracing",
                       {{"off", tr("Off", "关闭", "關閉", "オフ")},
                        {"shadows", tr("Shadows only", "仅阴影", "僅陰影", "影のみ")},
                        {"standard", tr("Standard", "标准", "標準", "標準")},
                        {"full", tr("Full", "完整", "完整", "フル")}}, rt_auto.c_str());
            PageRow& rt = rows_.rows.back();
            rt.enabled = cinema_ok && full_ls;
            if (!note.empty()) rt.tag = note;
            else if (!full_ls) rt.tag = tr("needs Full lighting", "需开启完整光照", "需開啟完整光照", "フル照明が必要");
            config_row(app, tr("Tire spray & dust", "胎雾与扬尘", "胎霧與揚塵", "水煙・砂埃"), "video", "tire_spray",
                       {{"original", tr("Original", "原版", "原版", "オリジナル")},
                        {"volumetric", tr("Volumetric", "体积雾", "體積霧", "ボリューム")}}, "original");
            PageRow& ts = rows_.rows.back();
            ts.enabled = cinema_ok;
            if (!note.empty()) ts.tag = note;
        }
        rows_.choice(tr("Loading pages", "加载页面速度", "載入頁面速度", "ロード画面"),
                     {tr("Quick", "快速", "快速", "高速"), tr("Original", "原版", "原版", "オリジナル")}, !v.quick_loading, [set](size_t i) { set([&](auto& n) { n.quick_loading = i == 0; }); });

        std::vector<std::pair<std::string, std::string>> gpus{{"0", automatic_renderer(app)}};
#if GT3R_GLES
#ifdef SDL_PLATFORM_WINDOWS
        gpus.emplace_back("1", "OpenGL ES (ANGLE)"), gpus.emplace_back("2", "OpenGL ES (Driver)");
#else
        gpus.emplace_back("1", "OpenGL ES");
#endif
#endif
        gpus.emplace_back("3", tr("None: the 2D pages only", "无（仅 2D 页面）", "無（僅 2D 頁面）", "なし（2Dのみ）"));
        PageRow& gpu = rows_.pick(tr("3D renderer", "3D 渲染后端", "3D 渲染後端", "3Dレンダラー"), gpus, std::to_string(int(v.gpu)), [set](const std::string& s) { set([&](auto& n) { n.gpu = settings::Gpu(std::atoi(s.c_str())); }); });
        if (app.renderer_needs_restart()) gpu.tag = tr("after a restart", "重启后生效", "重啟後生效", "再起動後に適用");
#if GT3R_GLES
        if (app.gpu() && app.gpu()->gles()) rows_.info(tr("Graphics driver", "图形驱动", "圖形驅動", "グラフィックスドライバ"), gt3r::render::gles::description());
        else
#endif
            rows_.info(tr("Graphics driver", "图形驱动", "圖形驅動", "グラフィックスドライバ"), driver_name(app));
    }

    // "Automatic" with what it took at this start. Another choice was running: not known until the restart.
    static std::string automatic_renderer(App& app) {
        if (app.video().gpu != settings::Gpu::Automatic || app.renderer_needs_restart()) return "Automatic";
        if (!app.gpu()) return "Automatic (2D pages only)";
        return "Automatic (" + (app.gpu()->gles() ? std::string("OpenGL ES") : driver_name(app)) + ")";
    }

    static std::string driver_name(App& app) {
        std::string d = app.gpu() ? app.gpu()->driver_name() : SDL_GetRendererName(app.renderer());
        return d == "metal" ? "Metal" : d == "vulkan" ? "Vulkan" : d == "direct3d12" ? "Direct3D 12" : d;
    }

    // --- Audio ---

    void audio(App& app) {
        App* a = &app;
        const App::Sound s = app.sound_settings();
        const auto set = [a](auto&& change) {
            App::Sound n = a->sound_settings();
            change(n);
            a->set_sound(n);
        };
        std::vector<std::pair<std::string, std::string>> devices{{"", "The system's"}};
        for (const std::string& d : gt3r::AudioEngine::playback_devices()) devices.emplace_back(d, d);
        if (std::none_of(devices.begin(), devices.end(), [&](const auto& d) { return d.first == s.device; })) devices.emplace_back(s.device, s.device + " (not connected)");
        rows_.pick(tr("Output device", "音频输出设备", "音訊輸出裝置", "出力デバイス"), devices, s.device, [set](const std::string& d) { set([&](auto& n) { n.device = d; }); });
        rows_.slider(tr("Music volume", "音乐音量", "音樂音量", "BGM音量"), s.music, 0, 1, 0.05f, settings::percent, [this, set, a](float v) {
            set([&](auto& n) { n.music = v; });
            preview(*a);
        });
        rows_.slider(tr("Effects volume", "音效音量", "音效音量", "効果音音量"), s.effects, 0, 1, 0.05f, settings::percent, [set, a](float v) {
            set([&](auto& n) { n.effects = v; });
            if (audio::AppSound* sound = a->sound()) sound->menu().play("ok");
        });
        rows_.choice(tr("Sounds behind you", "后方声场", "後方聲場", "後方サウンド"),
                     {tr("Plain stereo", "普通立体声", "一般立體聲", "ステレオ"), tr("Surround decoder", "环绕声解码", "環繞聲解碼", "サラウンド")}, s.rear_cue, [set](size_t i) { set([&](auto& n) { n.rear_cue = i == 1; }); });
        rows_.choice(tr("Sample interpolation", "音频采样插值", "音訊插值模式", "サンプル補間"),
                     {tr("PS2 (Gaussian)", "PS2 高斯插值", "PS2 高斯插值", "PS2（ガウシアン）"),
                      tr("Cubic", "三次插值", "三次插值", "キュービック"),
                      tr("Sinc (clearest, more CPU)", "Sinc（最清晰，耗CPU）", "Sinc（最清晰，耗CPU）", "Sinc（高音質・高負荷）")},
                     size_t(std::clamp(s.interpolation, 0, 2)),
                     [set](size_t i) { set([&](auto& n) { n.interpolation = int(i); }); });
        {
            static constexpr int kLimits[] = {gt3r::VoiceMixer::kVoices, 64, 96, 128, gt3r::VoiceMixer::kMaxVoices};
            size_t li = 0;
            for (size_t k = 0; k < 5; ++k)
                if (kLimits[k] <= s.voices) li = k;
            rows_.choice(tr("Sounds at once", "最大同时发声数", "最大同時發聲數", "同時発音数"),
                         {"46 (PS2)", "64", "96", "128", "256"}, li, [set](size_t i) { set([&](auto& n) { n.voices = kLimits[i]; }); });
        }
        your_music(app);
    }

    // Your music (audio/your_music.h): the songs' source, the next race's first song, the folder, what is in it, the pause's song.
    void your_music(App& app) {
        App* a = &app;
        audio::YourMusic& music = app.your_music();
        const gt3r::race::MusicLibrary& lib = music.library();
        const auto keep = [a](const char* key, const char* value) {
            a->config().set("music", key, value);
            a->save_config();
        };
        rows_.heading("Your music: MP3, FLAC, WAV and Ogg files play as race songs");
        static constexpr audio::SongSource kSources[] = {audio::SongSource::Game, audio::SongSource::Yours, audio::SongSource::Both};
        const size_t source = music.source() == audio::SongSource::Game ? 0 : music.source() == audio::SongSource::Yours ? 1 : 2;
        PageRow& src = rows_.choice("Race songs", {"The game's music list", "Your songs", "Both, mixed"}, source, [a, keep](size_t i) {
            a->your_music().set_source(kSources[std::min<size_t>(i, 2)]);
            keep("source", std::string(audio::song_source_name(kSources[std::min<size_t>(i, 2)])).c_str());
        });
        if (source != 0 && !lib.has_songs()) src.tag = "the game's until songs are found";
        rows_.choice("Next race starts with", {"The next song", "The same song"}, music.same_song(), [a, keep](size_t i) {
            a->your_music().set_same_song(i == 1);
            keep("next_race", i == 1 ? "same" : "next");
        });
        // Phones and tablets: a chosen folder by its name (its path is long), the game's as the Files app shows it.
        const bool mobile = gt3r::platform::is_mobile(), chosen = app.music_folder_chosen();
        std::string shown = app.music_folder();
        while (shown.size() > 1 && (shown.back() == '/' || shown.back() == '\\')) shown.pop_back();
        if (mobile) shown = shown.substr(shown.find_last_of("/\\") + 1);
        PageRow& folder = rows_.action("Music folder", chosen ? shown : mobile ? "GT4 Revisited > music" : "music, in the data folder", "choose another", [this, a] { choose_music_folder(*a); });
        if (chosen) folder.other = [a] { a->set_music_folder(""); }, folder.other_hint = "the game's music folder";
        if (!mobile || !chosen) rows_.action("Open the music folder", "", mobile ? "in the Files app" : "copy songs in", [this, a] { show(*a, a->music_folder()); });
        // Android: reading audio files not allowed (refused, or turned off in its settings).
        if (music_refused_ || (chosen && !app.music_access()))
            rows_.action("Allow music access", "Permissions > Music and audio", "open Android's settings", [this] {
                if (!gt3r::platform::open_app_settings()) say("Android's settings could not be opened", true);
            });
        std::string songs = lib.scanning() ? "looking for songs..." : lib.has_songs() ? count_text(lib.songs().size(), "song", "songs") : "none yet";
        if (!lib.scanning()) {
            if (chosen && !app.music_access()) songs = "music access is off";
            else if (!lib.folder_found() && !app.music_folder().empty() && !lib.has_songs()) songs = "folder not found";
            else if (lib.capped()) songs += " (the first ones kept)";
            // Files in other formats (AAC, Opus...) and damaged ones are skipped: said, as they are missing.
            if (const size_t skipped = lib.unplayable() + lib.broken())
                songs += ", " + count_text(skipped, "file", "files") + " skipped (" + (lib.broken() ? "damaged, or not MP3, FLAC, WAV or Ogg)" : "not MP3, FLAC, WAV or Ogg)");
        }
        rows_.action("Songs", songs, "look for new songs", [a] { a->your_music().rescan(); });
        if (lib.has_songs()) {
            const std::string checked = std::to_string(music.playlist().checked_count()) + " of " + std::to_string(lib.songs().size()) + " on the list";
            rows_.action(kSongListRow, checked, "check or uncheck songs", [this] { song_list_ = true, rows_.selected = 0, rows_.scroll.first = 0; });
        }
        rows_.choice("Song on the race's pause", {"Not shown", "Its title, and {L1} {R1} to skip"}, app.show_song(), [keep](size_t i) { keep("show_song", i ? "on" : "off"); });
    }

    // The player's songs, each checked (on the list) or not.
    // The performance benchmark's results (app/device_test.cpp): what it measured and what each Automatic setting is now.
    static constexpr const char* kBenchRow = "Performance benchmark";
    void open_bench_results() { bench_results_ = true, page_ = kDisplay, on_tabs_ = false, rows_.selected = 0, rows_.scroll.first = 0; }
    void bench_results(App& app) {
        const App::DeviceTestStatus t = app.device_test_status();
        const gt3r::render::device_test::FileState* f = app.device_test_result();
        page_title_ = kBenchRow;
        if (t.running) rows_.info("Running", "");
        else if (t.failed) rows_.info("The benchmark could not finish.", "");
        if (f && !t.running) {
            const gt3r::render::device_test::Result& r = *f->result;
            rows_.info("Graphics", app.device_test_gpu());
            for (const gt3r::render::device_test::ResultRow& row : gt3r::render::device_test::measured_rows(*f, "Ray tracing")) {
                if (row.heading) rows_.heading(row.label);
                else rows_.info(row.label, row.value);
            }
            rows_.heading("Automatic settings");
            const auto value = [&](const char* key) {
                for (const auto& [k, v] : r.values)
                    if (k == key) return v;
                return std::string();
            };
            // (a setting chosen by hand keeps its value: shown beside the benchmark's)
            const auto row = [&](const char* label, const char* key, const std::string& shown) {
                PageRow& p = rows_.info(label, shown);
                if (app.config().get("video", key)) p.tag = "set by you";
            };
            const std::string msaa = value("msaa");
            row("Anti-aliasing", "msaa", msaa.empty() || msaa == "1" ? "None" : msaa + "x MSAA");
            const std::string detail = value("car_detail");
            row("Car detail in races", "car_detail", detail == "full" ? "Full" : detail == "high" ? "High" : "Original");
            row("Tire smoke quality", "smoke_picture", value("smoke_picture") == "smaller" ? "Reduced" : "Full");
            // Lighting and ray tracing: tried where the passes run, when the highest settings hold 60 fps.
            const std::string lighting = value("lighting_shading"), rt = value("ray_tracing");
            if (lighting.empty()) {
                rows_.info("Lighting & shading", "Original").tag = "ray tracing needs Vulkan or Metal";
                rows_.info("Ray tracing", "Not tried");
            } else {
                row("Lighting & shading", "lighting_shading", lighting == "full" ? "Full" : lighting == "hdr" ? "HDR & bloom" : "Original");
                row("Ray tracing", "ray_tracing", rt == "full" ? "Full" : rt == "standard" ? "Standard" : rt == "shadows" ? "Shadows only" : "Off");
                PageRow& p = rows_.rows.back();
                if (p.tag.empty()) p.tag = r.trials.empty() ? "tried at 60 fps only" : r.trial < 0 ? "no tier held 60 fps" : "";
            }
            // (the 3D resolution is dynamic resolution's to move; the benchmark only lets it go lower)
            row("3D resolution", "render_scale", "Automatic");
            if (app.video().dynamic_resolution)
                rows_.info("Dynamic resolution's lowest", settings::percent(r.low_floor ? gt3r::platform::kMinRenderScale : gt3r::render::DynamicScale::kMin));
        }
        rows_.action("Run again", "", "run", [&app] { app.start_device_test(); }).enabled = app.gpu() != nullptr && app.disc() && !t.running;
    }

    static constexpr const char* kSongListRow = "Your songs' list";
    void song_list(App& app) {
        App* a = &app;
        audio::YourMusic& music = app.your_music();
        page_title_ = "Your songs";
        rows_.heading("Your songs: checked songs play (in the game's list's order, or shuffled as it is)");
        for (const gt3r::race::CustomSong& song : music.library().songs()) {
            const bool on = music.playlist().checked(song.id);
            std::string label = song.title.empty() ? song.rel : song.title;
            if (!song.artist.empty()) label += " / " + song.artist;
            PageRow& r = rows_.action(Ui::elide(label, 420), on ? "on the list" : "off", on ? "take it off" : "put it on", [a, id = song.id, on] { a->your_music().set_checked(id, !on); });
            r.bad = !on;
        }
    }

    void choose_music_folder(App& app) {
        if (music_picking_ || save_picking_) return;
        if (app.scripted()) { // (a scripted run's answer: GT4R_DIALOG)
            if (const char* path = SDL_getenv("GT4R_DIALOG")) app.set_music_folder(path);
            return;
        }
        if (!gt3r::platform::start_folder_pick(app.window(), app.music_folder(), gt3r::platform::FolderUse::Music)) return say("A folder picker could not be shown", true);
        music_picking_ = true;
    }

    void poll_music_pick(App& app) {
        if (pack_picking_ || save_picking_) return;
        // (also a picker left open by an earlier Settings page: answered here)
        const std::optional<gt3r::platform::FolderAnswer> answer = gt3r::platform::take_folder_pick();
        if (!answer) return;
        music_picking_ = false;
        using Kind = gt3r::platform::FolderAnswer::Kind;
        music_refused_ = answer->kind == Kind::NoAccess;
        switch (answer->kind) {
        case Kind::Picked: app.set_music_folder(answer->path); return;
        case Kind::Cancelled: break;
        case Kind::NoAccess: say("Music access was not allowed: Allow music access opens Android's settings", true); break;
        case Kind::Elsewhere: say("Choose a folder on this device or its memory card (not in a cloud drive)", true); break;
        default: say("A folder picker could not be shown", true); break;
        }
        app.follow_music_folder(false); // (access may have been allowed before a cancel)
    }
    // The menus' music while its volume is changed.
    void preview(App& app) {
        if (previewing_) return;
        if (audio::AppSound* sound = app.sound(); sound && sound->menu().start_music("arcade")) previewing_ = true;
    }
    void stop_preview(App& app) {
        if (!previewing_) return;
        previewing_ = false;
        if (audio::AppSound* sound = app.sound()) sound->menu().stop_music();
    }

    // --- Controls ---

    void controls(App& app) {
        App* a = &app;
        gt3r::InputManager& in = app.input();
        // (a touch screen's on-screen controls are player 1's whenever no controller is)
        const std::string first = in.device_name(0);
        rows_.action(tr("Player 1's controls", "1P 按键控制", "1P 按鍵控制", "プレイヤー1の操作"),
                     app.touch_ui() && first == "Keyboard" ? std::string(tr("Touch screen", "触控屏幕", "觸控螢幕", "タッチスクリーン")) : first,
                     tr("open", "打开", "開啟", "開く"), [a] { a->push(make_controls_screen(*a, 0)); });
        rows_.action(tr("Player 2's controls", "2P 按键控制", "2P 按鍵控制", "プレイヤー2の操作"), in.device_name(1),
                     tr("open", "打开", "開啟", "開く"), [a] { a->push(make_controls_screen(*a, 1)); });
        const auto keep = [a] {
            input::save_config(a->input(), a->config());
            a->save_config();
        };
        if (!gt3r::platform::is_mobile()) // (a phone's app in the background stops)
            rows_.choice("Another window in front", {"The race pauses", "Controllers keep driving"}, in.background(), [&in, keep](size_t i) { in.set_background(i == 1), keep(); });
#ifdef SDL_PLATFORM_WINDOWS
        PageRow& xbox = rows_.choice("Xbox controllers", {"XInput", "Raw Input, with the triggers' motors"}, in.xbox_rawinput(), [&in, keep](size_t i) { in.set_xbox_rawinput(i == 1), keep(); });
        if (const char* started = SDL_GetHint(SDL_HINT_JOYSTICK_RAWINPUT); started && in.xbox_rawinput() != (*started == '1')) xbox.tag = "after a restart";
#endif
        if (app.touch_ui()) touch(app);
        rows_.heading("Connected");
        const std::vector<std::string> names = in.device_names();
        for (const std::string& n : names) rows_.info(n, "");
        if (names.empty()) rows_.info(app.touch_ui() ? "Only the touch screen" : "Only the keyboard", "");
    }

    // Phones and tablets: the on-screen controls (the shared engine's, input/touch_controls.h) and the phone's own vibration.
    void touch(App& app) {
        App* a = &app;
        const gt3r::TouchConfig c = app.touch_config();
        using TC = gt3r::TouchConfig;
        const auto set = [a, c](const std::function<void(TC&)>& change) {
            TC n = c;
            change(n);
            a->set_touch_config(n);
        };
        const auto percent = [](float v) { return std::to_string(int(std::lround(v * 100))) + " %"; };
        rows_.heading("Touch screen");
        rows_.action("Layout", "", "place, size and hide the controls", [a] { a->push(make_touch_editor_screen()); });
        rows_.choice("On-screen controls", {"Shown after a touch", "Always shown", "Never shown"}, size_t(c.mode), [set](size_t i) { set([&](TC& n) { n.mode = TC::Mode(i); }); });
        rows_.choice("Steering", {"Drag on the left half", "Tilt the device", "Left and right buttons"}, size_t(c.steering),
                     [set](size_t i) { set([&](TC& n) { n.steering = TC::Steering(i); }); });
        rows_.choice("Pedals", {"Higher on the pedal, harder", "As hard as the screen is pressed", "Always all the way"}, size_t(c.pedals),
                     [set](size_t i) { set([&](TC& n) { n.pedals = TC::Pedals(i); }); });
        rows_.slider("Steering drag for full lock", c.steer_range, 0.03f, 0.5f, 0.01f, [percent](float v) { return percent(v) + " of the screen"; },
                     [set](float v) { set([&](TC& n) { n.steer_range = v; }); });
        rows_.slider("Tilt for full lock", c.tilt_range, 10, 90, 1, [](float v) { return std::to_string(int(std::lround(v))) + " degrees"; },
                     [set](float v) { set([&](TC& n) { n.tilt_range = v; }); });
        rows_.choice("Look around", {"Off", "Drag sideways on the open screen"}, c.look, [set](size_t i) { set([&](TC& n) { n.look = i == 1; }); });
        rows_.slider("Controls' opacity", c.opacity, 0.05f, 1, 0.05f, percent, [set](float v) { set([&](TC& n) { n.opacity = v; }); });
        rows_.slider("Controls' size", c.size, 0.6f, 1.6f, 0.05f, percent, [set](float v) { set([&](TC& n) { n.size = v; }); });
        rows_.choice("Pedals on the", {"Right, steering on the left", "Left, steering on the right"}, c.left_handed,
                     [set](size_t i) { set([&](TC& n) { n.left_handed = i == 1; }); });
        if (gt3r::InputManager::phone_vibration_available()) {
            gt3r::InputManager& in = app.input();
            rows_.choice("Phone vibration", {"Off", "When the controls have no motor"}, in.phone_vibration(), [a, &in](size_t i) {
                in.set_phone_vibration(i == 1);
                input::save_config(a->input(), a->config());
                a->save_config();
            });
        }
    }

    // --- Views & replays ---

    // The race reads these from the config as it starts and as its pause closes (race/replay_effects.h). `otherwise`:
    // the value while the config has none of `options`.
    void config_row(App& app, const char* label, const char* section, const char* key, const std::vector<std::pair<std::string, std::string>>& options, const char* otherwise) {
        App* a = &app;
        std::string now = gt3r::to_lower(app.config().get(section, key).value_or(otherwise));
        if (std::none_of(options.begin(), options.end(), [&](const auto& o) { return o.first == now; })) now = otherwise;
        rows_.pick(label, options, now, [a, section, key](const std::string& v) {
            a->config().set(section, key, v);
            a->save_config();
            a->prepare_rendering_passes();
            a->log_display(); // (the replays' passes are among its settings)
        });
    }

    void views(App& app) {
        const std::vector<gt3r::race::CustomCamera> cams = gt3r::race::load_custom_cameras(app.config());
        if (new_camera_ && gt3r::race::find_custom_camera(cams, new_camera_)) // a new camera saved: its page
            camera_page_ = std::exchange(new_camera_, 0), rows_.selected = 0, rows_.scroll.first = 0;
        if (camera_page_ && gt3r::race::find_custom_camera(cams, camera_page_)) return camera_page(app, cams);
        camera_page_ = 0;
        rows_.heading(tr("Races", "比赛视角", "比賽視角", "レース"));
        config_row(app, tr("Race HUD style", "赛中仪表盘", "賽中儀表盤", "レースHUD表示"), "video", "race_hud",
                   {{"classic", tr("Full gauges", "完整表盘", "完整表盤", "通常メーター")},
                    {"minimal", tr("Minimal bar", "极简底栏", "極簡底欄", "シンプル表示")}}, "classic");
        config_row(app, tr("Views", "可选视角", "可選視角", "カメラ視点"), "cameras", "race_views",
                   {{"original", tr("The game's three", "原版三种视角", "原版三種視角", "オリジナルの3種")}, {"all", tr("All", "全部视角", "全部視角", "すべて")}}, "original");
        config_row(app, tr("In-car camera", "车内视角抖动", "車內視角晃動", "車内カメラの揺れ"), "cameras", "in_car_shake",
                   {{"off", tr("Steady", "平稳", "平穩", "安定")}, {"on", tr("Shakes as the game's", "与原版一致", "與原版一致", "オリジナル通り")}}, "on");
        your_cameras(app, cams);
        rows_.heading(tr("Replays", "回放特效", "重播特效", "リプレイ"));
        // (screen_race.cpp: on, the Replay Theater's and the photo drive's Select opens Gran Turismo 4's own photo pause, as the
        // original; off, it holds the replay still as every other replay's does, with our photo mode and the video export.)
        config_row(app, tr("GT4 photo pause", "GT4 原版拍照暂停", "GT4 原版拍照暫停", "GT4フォト一時停止"), "replays", "gt4_photo_pause",
                   {{"on", tr("As the original game", "原版拍照模式", "原版拍照模式", "オリジナル通り")},
                    {"off", tr("Our photo mode and video export", "自由拍照模式", "自由拍照模式", "フリーフォトモード")}}, "on");
        const std::vector<std::pair<std::string, std::string>> drawn{{"off", tr("Not drawn", "关闭", "關閉", "オフ")}, {"on", tr("As the game draws it", "开启", "開啟", "オン")}};
        const bool full_lighting = app.effect_settings().use_full_lighting() &&
                                   app.gpu() && app.gpu()->cinema_supported() &&
                                   app.video().gpu == settings::Gpu::Automatic;
        config_row(app, tr("Heat haze", "热浪扭曲", "熱浪扭曲", "陽炎エフェクト"), "video", "heat_haze", drawn, "off");
        config_row(app, tr("Vignette", "暗角效果", "暗角效果", "ビネット"), "video", "replay_vignette", drawn, "on");
        config_row(app, tr("Motion blur", "动态残影/模糊", "動態殘影/模糊", "モーションブラー"), "video", "replay_trail",
                   {{"off", tr("Not drawn", "关闭", "關閉", "オフ")},
                    {"trail", tr("Original trail", "原版残影", "原版殘影", "オリジナル残像")},
                    {"on", tr("Shutter blur", "快门模糊", "快門模糊", "シャッターブラー")}}, "on");
        if (!full_lighting && gt3r::to_lower(app.config().get("video", "replay_trail").value_or("on")) == "on")
            rows_.rows.back().tag = tr("original trail until Full lighting", "需完整光照", "需完整光照", "フル照明が必要");
        config_row(app, tr("Depth of field", "景深模糊", "景深模糊", "被写界深度"), "video", "depth_of_field",
                   {{"off", tr("Not drawn", "关闭", "關閉", "オフ")}, {"standard", tr("Standard", "标准", "標準", "標準")}, {"high", tr("High", "高", "高", "高")}}, "high");
        if (full_lighting && gt3r::to_lower(app.config().get("video", "depth_of_field").value_or("high")) != "off")
            rows_.rows.back().tag = tr("optical bokeh", "光学散景", "光學散景", "光学ボケ");
        if (!app.gpu())
            for (PageRow& r : rows_.rows) r.enabled = false;
    }

    // --- Your cameras (engine race/custom_cameras.h): the change-view button comes to them after the built-in views, in the
    // list's order. A camera's row opens its page (camera_page_) to rename, switch, edit, reorder, copy, export or delete it.
    // The camera editor is a race (make_camera_editor_screen): it needs a disc, and saves the camera itself.

    void your_cameras(App& app, const std::vector<gt3r::race::CustomCamera>& cams) {
        App* a = &app;
        rows_.heading("Your cameras");
        for (const gt3r::race::CustomCamera& c : cams) {
            const int id = c.id;
            if (select_camera_ == id) rows_.selected = int(rows_.rows.size()), select_camera_ = 0;
            rows_.action(c.name, c.enabled ? "Enabled" : "Disabled", "open", [this, id] {
                camera_page_ = id, message_.clear(), rows_.selected = 0, rows_.scroll.first = 0;
            });
        }
        const bool disc = app.db() != nullptr, room = int(cams.size()) < gt3r::race::CustomCamera::kMaxCameras;
        PageRow& add = rows_.action("New camera", !disc ? "needs a disc" : room ? "placed round your car in a moment of a race" : "as many as there can be", "place it", [this, a, cams] {
            gt3r::race::CustomCamera c;
            c.id = gt3r::race::new_custom_camera_id(cams);
            c.name = gt3r::race::new_custom_camera_name(cams);
            new_camera_ = c.id; // (its page once saved)
            a->push(make_camera_editor_screen(*a, std::move(c), true));
        });
        add.enabled = disc && room;
        PageRow& in = rows_.action("Import cameras", room ? "a camera file's, added after yours" : "as many as there can be", "choose the file", [this, a] {
            camera_import_ = true;
            camera_file_.open_file(*a, kCameraFilters, int(SDL_arraysize(kCameraFilters)));
        });
        in.enabled = room && !camera_file_.waiting();
        PageRow& out = rows_.action("Export all cameras", "into a file, to keep or to share", "choose the place", [this, a, cams] { export_cameras(*a, cams, "GT4R cameras.ini"); });
        out.enabled = !cams.empty() && !camera_file_.waiting();
    }

    void camera_page(App& app, const std::vector<gt3r::race::CustomCamera>& cams) {
        App* a = &app;
        const size_t i = size_t(std::find_if(cams.begin(), cams.end(), [&](const gt3r::race::CustomCamera& c) { return c.id == camera_page_; }) - cams.begin());
        const gt3r::race::CustomCamera c = cams[i];
        const auto store = [a](const std::vector<gt3r::race::CustomCamera>& v) {
            gt3r::race::save_custom_cameras(a->config(), v);
            a->save_config();
        };
        page_title_ = c.name;
        rows_.action("Name", c.name, "type a new one", [this, a, c] {
            naming_id_ = c.id;
            name_field_.open(*a, "Camera name", "OK", c.name);
        });
        rows_.choice("Status", {"Disabled", "Enabled"}, c.enabled ? 1 : 0, [cams, i, store](size_t v) {
            std::vector<gt3r::race::CustomCamera> n = cams;
            n[i].enabled = v == 1;
            store(n);
        });
        PageRow& edit = rows_.action("Edit the view", app.db() ? "round your car in a moment of a race" : "needs a disc", "place it", [a, c] { a->push(make_camera_editor_screen(*a, c, false)); });
        edit.enabled = app.db() != nullptr;
        rows_.info("Order", std::to_string(i + 1) + " of " + std::to_string(cams.size()) + ", after the built-in views");
        PageRow& up = rows_.action("Move earlier", "the camera button comes to it sooner", "move it", [cams, i, store] {
            std::vector<gt3r::race::CustomCamera> n = cams;
            std::swap(n[i], n[i - 1]);
            store(n);
        });
        up.enabled = i > 0;
        PageRow& down = rows_.action("Move later", "the camera button comes to it later", "move it", [cams, i, store] {
            std::vector<gt3r::race::CustomCamera> n = cams;
            std::swap(n[i], n[i + 1]);
            store(n);
        });
        down.enabled = i + 1 < cams.size();
        PageRow& copy = rows_.action("Duplicate", "a copy after it, to make a variation", "copy it", [this, cams, i, store] {
            std::vector<gt3r::race::CustomCamera> n = cams;
            gt3r::race::CustomCamera k = n[i];
            k.id = gt3r::race::new_custom_camera_id(n);
            k.name = (k.name + " copy").substr(0, gt3r::race::CustomCamera::kMaxName);
            n.insert(n.begin() + std::ptrdiff_t(i) + 1, k);
            store(n);
            camera_page_ = k.id, rows_.selected = 0;
        });
        copy.enabled = int(cams.size()) < gt3r::race::CustomCamera::kMaxCameras;
        PageRow& out = rows_.action("Export this camera", "into a file, to keep or to share", "choose the place", [this, a, c] { export_cameras(*a, {c}, gt3r::race::camera_file_name(c.name)); });
        out.enabled = !camera_file_.waiting();
        rows_.action("Delete", "", "delete it", [this, cams, i, store] {
            question_.ask("Delete the camera?", {"\"" + cams[i].name + "\" is removed."}, "Delete", "Keep", [this, cams, i, store] {
                std::vector<gt3r::race::CustomCamera> n = cams;
                n.erase(n.begin() + std::ptrdiff_t(i));
                store(n);
                camera_page_ = 0;
                if (!n.empty()) select_camera_ = n[std::min(i, n.size() - 1)].id;
            });
        });
    }

    void export_cameras(App& app, std::vector<gt3r::race::CustomCamera> cams, const std::string& name) {
        camera_import_ = false, camera_export_ = std::move(cams);
        camera_file_.save_file(app, kCameraFilters, int(SDL_arraysize(kCameraFilters)), name);
    }

    // The file window's answer: the cameras written to it, or the ones in it added.
    void poll_camera_file(App& app) {
        std::string path, error;
        if (!camera_file_.take(path, error)) return;
        if (path.empty()) {
            if (!error.empty()) say(error, true);
            return;
        }
        const std::string file = gt3r::platform::picked_file_name(path);
        if (!camera_import_) {
            const std::string text = gt3r::race::export_custom_cameras(camera_export_);
            const bool ok = gt3r::write_host_file(path, ByteSpan(reinterpret_cast<const u8*>(text.data()), text.size()));
            say(ok ? "Exported " + count_text(camera_export_.size(), "camera", "cameras") + " to " + file : "Could not save " + file, !ok);
            return;
        }
        const std::optional<Bytes> b = gt3r::read_host_file(path);
        const std::vector<gt3r::race::CustomCamera> in = b ? gt3r::race::import_custom_cameras(std::string_view(reinterpret_cast<const char*>(b->data()), b->size())) : std::vector<gt3r::race::CustomCamera>{};
        if (in.empty()) return say(b ? "No cameras in " + file : "Could not read " + file, true);
        std::vector<gt3r::race::CustomCamera> cams = gt3r::race::load_custom_cameras(app.config());
        const int added = gt3r::race::add_custom_cameras(cams, in);
        gt3r::race::save_custom_cameras(app.config(), cams);
        app.save_config();
        std::string said = "Imported " + count_text(size_t(added), "camera", "cameras") + " from " + file;
        if (size_t(added) < in.size()) said += " (" + std::to_string(gt3r::race::CustomCamera::kMaxCameras) + " cameras at most)";
        say(said);
        if (added > 0) select_camera_ = cams[cams.size() - size_t(added)].id, camera_page_ = 0;
    }

    // A camera's name: a real keyboard's typing, or ours on a pad.
    void name_camera(App& app) {
        const TextField::Result r = name_field_.update(app);
        if (r == TextField::Result::None) return;
        std::string name(gt3r::trim(name_field_.text));
        if (r != TextField::Result::Done || name.empty()) return;
        std::vector<gt3r::race::CustomCamera> cams = gt3r::race::load_custom_cameras(app.config());
        for (gt3r::race::CustomCamera& c : cams)
            if (c.id == naming_id_) c.name = name.substr(0, gt3r::race::CustomCamera::kMaxName);
        gt3r::race::save_custom_cameras(app.config(), cams);
        app.save_config();
    }

    // --- Disc & saves ---

    void disc(App& app) {
        App* a = &app;
        if (!discs_known_) {
            discs_known_ = true;
            discs_.clear();
            auto add_disc = [&](const std::string& p, bool from_folder) {
                for (const Known& e : discs_)
                    if (gt3r::platform::same_disc_path(e.path, p)) return;
                const bool exists = p.find("://") != std::string::npos || gt3r::disc_image_exists(p);
                discs_.push_back({p, exists, app.disc_record(p), from_folder});
            };
            for (const std::string& p : app.recent_discs()) add_disc(p, false);
            for (const std::string& p : app.folder_discs()) add_disc(p, true);
        }
        rows_.choice(tr("Language", "菜单语言 / Language", "選單語言 / Language", "メニュー言語 / Language"),
                     {"English", "简体中文", "繁體中文", "日本語"},
                     static_cast<size_t>(app.language()),
                     [a](size_t i) { a->set_language(static_cast<UiLang>(i)); });
        const std::string current = app.disc() ? app.config().get("game", "disc").value_or("") : "";
        if (app.disc()) {
            const DiscInfo& d = app.disc()->info();
            rows_.info(tr("Disc", "当前光盘", "目前光碟", "現在のディスク"), d.description + (d.serial.empty() ? std::string() : ", " + d.key + " v" + d.version));
            rows_.info(tr("Its files", "光盘校验", "光碟校驗", "ファイル検証"),
                       d.verified ? tr("a tested release's own", "已验证官方原版", "已驗證官方原版", "検証済みオリジナル")
                       : d.modified ? tr("a modified copy of a tested release", "修改版光盘镜像", "修改版光碟映像", "改変コピー")
                                    : tr("not a tested release", "未验证版本", "未驗證版本", "未検証リリース"));
            if (d.problem.empty()) rows_.info(tr("The image", "镜像完整性", "映像完整性", "イメージ状態"), tr("complete", "完整", "完整", "完全"));
            else {
                PageRow& r = rows_.info(tr("The image", "镜像完整性", "映像完整性", "イメージ状態"), tr("not complete", "不完整", "不完整", "不完全"));
                r.bad = true;
                for (const std::string& line : Ui::wrap(d.problem, 560)) rows_.info(line, "");
            }
        }
#if defined(SDL_PLATFORM_SWITCH)
        rows_.action(tr("Rescan disc folder", "重新扫描光盘目录", "重新掃描光碟目錄", "ディスクフォルダを再スキャン"),
                     app.data_dir(),
                     tr("rescan", "重新扫描", "重新掃描", "再スキャン"),
                     [this, a] {
                         discs_known_ = false;
                         const size_t n = a->folder_discs().size();
                         say(ui_lang() == UiLang::ZhCn ? "已在 " + a->data_dir() + " 中扫描到 " + std::to_string(n) + " 个光盘镜像（支持 .iso / .chd / FAT32 分卷）。"
                           : ui_lang() == UiLang::ZhTw ? "已在 " + a->data_dir() + " 中掃描到 " + std::to_string(n) + " 個光碟映像（支援 .iso / .chd / FAT32 分卷）。"
                           : ui_lang() == UiLang::Ja   ? a->data_dir() + " 内で " + std::to_string(n) + " 件のディスクイメージを検出しました。"
                                                       : "Found " + std::to_string(n) + (n == 1 ? " disc image in " : " disc images in ") + a->data_dir());
                     });
#else
        rows_.action(tr("Open a disc image", "打开光盘镜像", "開啟光碟映像", "ディスクイメージを開く"),
                     ".iso / .chd", tr("choose the file", "选择文件", "選擇檔案", "ファイルを選択"), [a] { a->show_open_dialog(); });
#endif
        if (!app.last_error().empty()) {
            rows_.info(tr("The last one could not be opened", "上次打开失败", "上次開啟失敗", "前回開けませんでした"), "").bad = true;
            for (const std::string& line : Ui::wrap(app.last_error(), 560)) rows_.info(line, "");
        }
        if (!discs_.empty())
            rows_.heading(tr("Available & recent discs (built-in NSP RomFS + SD folder .iso / .chd)",
                             "内置与可用光盘（已内置于大 NSP，亦支持读取 SD 目录额外 .iso / .chd）",
                             "內建與可用光碟（已內建於大 NSP，亦支援讀取 SD 目錄額外 .iso / .chd）",
                             "内蔵・利用可能なディスク（NSP内蔵 + SDフォルダ内の .iso / .chd）"));
        for (const Known& k : discs_) {
            const bool open = !current.empty() && gt3r::platform::same_disc_path(k.path, current);
            const bool builtin = k.path.rfind("romfs:/", 0) == 0;
            std::string label = gt3r::platform::disc_file_name(k.path);
            std::string what;
            if (label == "01_GT4_CN.gt4d") {
                label = tr("GT4 (China, Simplified Chinese)", "跑车浪漫旅 4（简中原版）", "跑車浪漫旅 4（簡中原版）", "GT4（中国語・簡体字版）");
                what = tr("Built-in NSP  SCCS-60002", "内置 · 原版完整内容", "內建 · 原版完整內容", "内蔵 · オリジナル本編");
            } else if (label == "02_GT4_SpecII_PSP.gt4d") {
                label = tr("GT4 Spec II (SC/TC + PSP Cars MOD)", "GT4 Spec II（繁简中文+PSP车辆MOD）", "GT4 Spec II（繁簡中文+PSP車輛MOD）", "GT4 Spec II（中文+PSP車種MOD）");
                what = tr("Built-in NSP  SCUS-97436", "内置 · 繁中(US)/简中(FR)", "內建 · 繁中(US)/簡中(FR)", "内蔵 · Spec II + PSP車MOD");
            } else if (label == "03_GT4_Prologue_CN.gt4d") {
                label = tr("GT4 Prologue (CN Voice Tutorial)", "跑车浪漫旅 4 序章（中文配音教程）", "跑車浪漫旅 4 序章（中文配音教程）", "GT4 プロローグ（中国語音声）");
                what = tr("Built-in NSP  SCAJ-20066", "内置 · 中文语音驾驶学院", "內建 · 中文語音駕駛學院", "内蔵 · 中国語ナレーション");
            } else if (k.record) {
                what = k.record->description + (k.record->modified ? tr(", modified", "（已修改）", "（已修改）", "（改変）") : "");
            } else if (auto desc = Disc::peek_packed_description(k.path)) {
                what = *desc;
            } else {
                what = tr("found in folder", "目录内发现（点击加载）", "目錄內發現（點擊載入）", "フォルダ内で検出");
            }
            PageRow& r = rows_.action(label,
                                      open ? tr("in use", "使用中", "使用中", "使用中") : !k.there ? tr("not found", "未找到文件", "找不到檔案", "見つかりません") : what,
                                      open || !k.there ? "" : tr("open", "打开切换", "開啟切換", "開く"),
                                      [a, open, k] {
                                          if (!open && k.there) a->request_disc(k.path);
                                      });
            r.bad = !k.there;
            if (!k.from_folder && !builtin)
                r.other = [this, a, path = k.path] { a->forget_disc(path), discs_known_ = false; }, r.other_hint = tr("off the list", "移出列表", "移出列表", "一覧から削除");
        }
        save_rows(app);
        rows_.action(tr("Saved games", "存档列表", "存檔列表", "セーブ一覧"), "", tr("open the list", "打开列表", "開啟列表", "一覧を開く"), [a] { a->push(make_saves_screen(*a)); });
        // The server the races over the internet meet through (the offered one until another or none is chosen; the Multi-LAN
        // Race's page takes a name typed).
        rows_.heading(tr("Online races", "联机赛事", "連線賽事", "オンラインレース"));
        {
            const std::string now = online_server(app.config());
            std::vector<std::pair<std::string, std::string>> servers{{"", tr("none", "无", "無", "なし")}, {kOfferedServer, kOfferedServer}};
            if (!now.empty() && now != kOfferedServer) servers.emplace_back(now, now);
            rows_.pick(tr("Internet server", "联机服务器", "連線伺服器", "インターネットサーバー"), servers, now, [a](const std::string& v) {
                a->config().set("online", "server", v);
                a->save_config();
            });
        }
        updates_rows(app);
        rows_.heading(tr("This app", "程序设置", "程式設定", "このアプリ"));
        rows_.choice(tr("Starts in", "开机默认进入", "開機預設進入", "起動時の画面"),
                     {tr("The game", "直接进入游戏", "直接進入遊戲", "ゲーム本編"), tr("The home screen", "GT4R 主菜单", "GT4R 主選單", "GT4R ホーム画面")},
                     app.config().get("game", "start").value_or("game") == "hub", [a](size_t i) {
                         a->config().set("game", "start", i ? "hub" : "game");
                         a->save_config();
                     });
        rows_.action(tr("Data folder", "数据目录", "資料目錄", "データフォルダ"), app.data_dir(), tr("open it", "打开", "開啟", "開く"), [this, a] { show(*a, a->data_dir()); });
        rows_.action(tr("Screenshots (F12)", "截图目录 (F12)", "截圖目錄 (F12)", "スクリーンショット"), "", tr("open the folder", "打开目录", "開啟目錄", "フォルダを開く"), [this, a] {
            SDL_CreateDirectory((a->data_dir() + "screenshots").c_str());
            show(*a, a->data_dir() + "screenshots");
        });
        const std::string log = gt3r::log_file::path();
        if (!log.empty()) {
            rows_.action(tr("Log of this session", "本次运行日志", "本次執行日誌", "今回のログ"), "", tr("open it", "查看", "檢視", "開く"), [this, a, log] { show(*a, log); });
            const std::string before = app.data_dir() + log_file_name(true);
            if (gt3r::host_path_exists(before)) rows_.action(tr("Log of the session before", "上次运行日志", "上次執行日誌", "前回のログ"), "", tr("open it", "查看", "檢視", "開く"), [this, a, before] { show(*a, before); });
            rows_.action(tr("Copy both logs", "复制日志", "複製日誌", "ログをコピー"), tr("to the clipboard", "到剪贴板", "至剪貼簿", "クリップボードへ"), tr("copy", "复制", "複製", "コピー"), [this, log, before] { copy_logs(log, before); });
        }
        rows_.info(tr("Version", "版本信息", "版本資訊", "バージョン"), "GT4 Revisited " GT4R_VERSION ", engine " GT3R_VERSION);
        rows_.info(tr("Settings file", "配置文件", "設定檔", "設定ファイル"), app.config_path());
    }

    // The update check (app/updates.h) and the Discord status (app/presence.h).
    void updates_rows(App& app) {
        App* a = &app;
        Updates& up = updates();
        rows_.heading(tr("Updates", "版本更新", "版本更新", "アップデート"));
        const bool launcher = started_by_launcher(); // (it installs every release: only online play's minimum here, no download)
        rows_.choice(launcher ? tr("Online version check", "联机版本检查", "連線版本檢查", "オンライン版確認")
                              : tr("Check for updates", "检查更新", "檢查更新", "アップデート確認"),
                     {tr("Only when asked", "仅手动检查", "僅手動檢查", "手動のみ"), tr("At startup", "启动时检查", "啟動時檢查", "起動時に確認")}, Updates::enabled(app),
                     [a](size_t i) { Updates::set_enabled(*a, i == 1); });
        rows_.action(tr("Check now", "立即检查", "立即檢查", "今すぐ確認"), up.status_text(),
                     std::string(tr("ask ", "查询 ", "查詢 ", "確認: ")) + Updates::server(app), [a] { updates().check_now(*a); });
        rows_.info(tr("This version", "当前版本", "目前版本", "現在のバージョン"), net::this_version().to_string());
        rows_.info(tr("Latest release", "最新版本", "最新版本", "最新リリース"),
                   (up.latest().known() ? up.latest().number() : std::string(tr("unknown", "未知", "未知", "不明"))) + (up.checked().empty() ? "" : "  (" + up.checked() + ")"));
        // (races through the relay server need it; the local network and addresses never do)
        rows_.info(tr("Online play needs", "联机最低版本", "連線最低版本", "オンライン要件"),
                   up.min_online().known() ? "v" + up.min_online().number() + "+" : std::string(tr("any version", "任意版本", "任意版本", "任意")));
        const gt3r::net::UpdateLinks links = up.links();
        const bool due = up.prompt() != gt3r::net::UpdatePrompt::None;
        if (!launcher)
            rows_.action(tr("Download update", "下载更新", "下載更新", "更新をダウンロード"),
                         due ? "v" + up.latest().number() : up.known() ? std::string(tr("up to date", "已是最新", "已是最新", "最新です")) : std::string(tr("no release known", "暂无更新信息", "暫無更新資訊", "情報なし")),
                         tr("open the update", "打开更新", "開啟更新", "開く"), [] { updates().open_dialog(); }).enabled = due;
        rows_.action(tr("Release notes", "更新日志", "更新日誌", "リリースノート"),
                     links.notes.empty() ? std::string(tr("not known yet", "暂无", "暫無", "未取得")) : links.notes,
                     tr("open the page", "打开页面", "開啟頁面", "ページを開く"), [] { updates().open_notes(); }).enabled = !links.notes.empty();
        if (Presence::supported() && !Presence::app_id(app).empty()) {
            rows_.heading("Discord");
            rows_.choice(tr("Show what you're playing", "显示正在游玩的状态", "顯示正在遊玩的狀態", "プレイ状況を表示"),
                         {tr("No", "关闭", "關閉", "オフ"), tr("Yes", "开启", "開啟", "オン")}, Presence::enabled(app), [a](size_t i) { discord_status().set_enabled(*a, i == 1); });
            // (online through a relay server: the session code, for friends to join with)
            rows_.choice(tr("Show the join code", "显示联机房间码", "顯示連線房間碼", "参加コードを表示"),
                         {tr("No", "关闭", "關閉", "オフ"), tr("Yes", "开启", "開啟", "オン")}, Presence::show_join_code(app), [a](size_t i) { discord_status().set_show_join_code(*a, i == 1); });
            rows_.info("Discord", discord_status().status_text(app));
        }
    }

    // The save folder: another one (such as one a sync app keeps the same on the player's other devices; Android: any folder its
    // picker offers, read and written through its provider), or the data folder again.
    void save_rows(App& app) {
        App* a = &app;
        rows_.heading("Saves");
        const bool mobile = gt3r::platform::is_mobile(), chosen = app.save_dir_chosen();
        const bool picked = gt3r::platform::is_document_tree_path(app.save_dir()); // (Android's)
        // Looked at again when the folder changes (a picked folder's name and access are its provider's).
        if (saves_view_.folder != app.save_dir()) {
            saves_view_.folder = app.save_dir();
            saves_view_.reachable = app.save_dir_reachable();
            std::string shown = saves_view_.folder;
            while (shown.size() > 1 && (shown.back() == '/' || shown.back() == '\\')) shown.pop_back();
#if defined(SDL_PLATFORM_ANDROID)
            if (picked) shown = gt3r::platform::document_tree_name(gt3r::platform::document_tree_of(shown));
            if (picked && shown.empty()) shown = "the folder chosen";
#endif
            // Phones and tablets: a chosen folder by its name (its path is long), the game's as the Files app shows it.
            if (mobile && !picked) shown = shown.substr(shown.find_last_of("/\\") + 1);
            if (!chosen) shown = mobile ? "GT4 Revisited" : "the data folder";
            saves_view_.shown = std::move(shown);
        }
        PageRow& saves = rows_.action("Save folder", saves_view_.shown, "choose another", [this, a] { choose_save_folder(*a); });
        if (chosen) saves.other = [this, a] { use_save_folder(*a, ""); }, saves.other_hint = "the data folder";
        if (chosen && !saves_view_.reachable) {
            rows_.info("The folder can't be reached", "").bad = true;
            for (const std::string& line : Ui::wrap("It is gone, its drive or memory card is out, or the game no longer has access to it. Choose it again, or go back to the data folder.", 560))
                rows_.info(line, "");
        }
        if (!picked && (!mobile || !chosen)) rows_.action("Open the save folder", "", mobile ? "in the Files app" : "open it", [this, a] { show(*a, a->save_dir()); });
    }

    void choose_save_folder(App& app) {
        if (save_picking_ || music_picking_ || pack_picking_) return;
        if (app.scripted()) { // (a scripted run's answer: GT4R_DIALOG)
            if (const char* path = SDL_getenv("GT4R_DIALOG")) use_save_folder(app, path);
            return;
        }
        if (!gt3r::platform::start_folder_pick(app.window(), app.save_dir_chosen() ? app.save_dir() : std::string(), gt3r::platform::FolderUse::Saves))
            return say("A folder picker could not be shown", true);
        save_picking_ = true;
    }

    void poll_save_pick(App& app) {
        if (!save_picking_) return;
        const std::optional<gt3r::platform::FolderAnswer> answer = gt3r::platform::take_folder_pick();
        if (!answer) return;
        save_picking_ = false;
        using Kind = gt3r::platform::FolderAnswer::Kind;
        switch (answer->kind) {
        case Kind::Picked: use_save_folder(app, answer->path); break;
        case Kind::Cancelled: break;
        case Kind::NotKept: say("That folder's app doesn't let the game keep using it: choose another", true); break;
        default: say("A folder picker could not be shown", true); break;
        }
    }

    void use_save_folder(App& app, const std::string& path) {
        bool its_own = false;
        const std::string why = app.set_save_dir(path, &its_own);
        if (!why.empty()) return say(why, true);
        saves_view_.folder.clear(); // (shown again)
        std::string where = app.save_dir_chosen() ? app.save_dir() : std::string("the data folder");
        if (gt3r::platform::is_document_tree_path(where)) where = "the folder chosen";
        say((its_own ? "The games already there are used: " : "Games, replays and photos are kept there now: ") + where);
    }

    void show(App& app, const std::string& path) {
        if (app.scripted()) return say("(not opened in a scripted run) " + path);
        if (!gt3r::platform::open_user_folder(path, app.data_dir())) say("It could not be opened: " + path, true);
    }

    void copy_logs(const std::string& now, const std::string& before) {
        std::string text;
        for (const std::string& p : {before, now})
            if (const auto b = gt3r::read_host_file(p)) text += "--- " + fs::path(p).filename().string() + "\n" + std::string(b->begin(), b->end()) + "\n";
        // (the clipboard of a scripted run is left alone)
        if (scripted_ || SDL_SetClipboardText(text.c_str())) say("Copied (" + std::to_string(text.size() / 1024 + 1) + " KB).");
        else say(std::string("Not copied: ") + SDL_GetError(), true);
    }

    // --- Mods ---

    static std::string contents(const gt3r::ModInfo& m) {
        std::string out;
        const auto add = [&out](const std::string& s) { out += (out.empty() ? "" : ", ") + s; };
        if (!m.files.empty()) add(count_text(m.files.size(), "file", "files"));
        if (!m.makers.empty()) add(count_text(m.makers.size(), "maker", "makers"));
        if (!m.cars.empty()) add(count_text(m.cars.size(), "car", "cars"));
        if (m.texture_count() != 0) add(count_text(m.texture_count(), "texture", "textures"));
        return out.empty() ? "nothing this game reads" : out;
    }

    void mods(App& app) {
        App* a = &app;
        rows_.action(tr("Install a mod", "安装 Mod", "安裝 Mod", "Modをインストール"), gt3r::platform::is_mobile() ? ".zip" : tr(".zip, or drop it on the window", ".zip 文件或拖放至此", ".zip 檔案或拖放至此", ".zip またはドロップ"), tr("choose the file", "选择文件", "選擇檔案", "選択"), [this, a] { archive_.open_file(*a, kZipFilters, SDL_arraysize(kZipFilters)); });
        rows_.action(tr("Mods folder", "Mods 目录", "Mods 目錄", "Modフォルダ"), app.mods_dir(), tr("open it", "打开", "開啟", "開く"), [this, a] { show(*a, a->mods_dir()); });
        {
            const settings::Video v = app.video();
            rows_.choice(tr("Texture packs", "高清贴图包", "高畫質貼圖包", "テクスチャパック"),
                         {tr("The game's own textures", "关闭（原版贴图）", "關閉（原版貼圖）", "オフ（オリジナル）"), tr("The mods' textures", "开启（使用画质包）", "開啟（使用畫質包）", "オン（Modテクスチャ）")},
                         v.texture_packs, [a](size_t i) {
                             settings::Video n = a->video();
                             n.texture_packs = i == 1;
                             a->set_video(n);
                         });
        }
        rows_.action("Save the game's textures", "for making a pack", "save them", [this, a] {
            question_.ask("Save the game's textures?", {"Every car's, course's and figure's texture as a PNG picture,", "a few minutes and about a gigabyte, into", Ui::elide(dump_dir(*a), 340)}, "Save", "Cancel",
                          [this, a] { dump_.start(*a, dump_dir(*a)); });
        });
        rows_.action("Add a PCSX2 texture pack", "folder or ZIP", "choose a source", [this, a] {
            if (pack_picking_ || save_picking_ || job_ || dump_.running()) return;
            question_.ask("Add a PCSX2 texture pack",
                          {"Choose a folder to use it in place, or a ZIP to unpack into Mods."},
                          "Choose ZIP", "Choose folder",
                          [this, a] { archive_.open_file(*a, kZipFilters, SDL_arraysize(kZipFilters)); },
                          [this, a] {
                              if (a->scripted()) {
                                  if (const char* path = SDL_getenv("GT4R_DIALOG")) register_pack(*a, path);
                                  return;
                              }
                              pack_picking_ = gt3r::platform::start_folder_pick(a->window(), "", gt3r::platform::FolderUse::Saves);
                              if (!pack_picking_) say("A folder picker could not be shown.", true);
                          });
        });
        if (!app.vfs() || app.vfs()->mods().empty()) {
#if defined(SDL_PLATFORM_SWITCH)
            if (!app.switch_dlc2_mounted()) {
                rows_.info(tr("Optional HD Tracks DLC2", "可选高清赛道贴图 DLC2", "可選高畫質賽道貼圖 DLC2", "任意の高画質コース DLC2"),
                           tr("Not installed (03_GT4R_v0.2.1_HD_Tracks_DLC2.nsp)",
                              "未安装（可按需安装 03_GT4R_v0.2.1_HD_Tracks_DLC2.nsp）",
                              "未安裝（可按需安裝 03_GT4R_v0.2.1_HD_Tracks_DLC2.nsp）",
                              "未インストール（03_GT4R_v0.2.1_HD_Tracks_DLC2.nsp）"));
            }
#endif
            return;
        }
        rows_.heading("The upper one wins where two change the same file");
        for (const settings::ModPlace& place : places(app))
            for (const gt3r::ModInfo& m : app.vfs()->mods())
                if (m.id == place.id) {
                    PageRow& r = rows_.choice(m.version.empty() ? m.name : m.name + "  " + m.version, {"Not used", "Used"}, m.enabled, [a, id = m.id](size_t i) { a->set_mod_enabled(id, i == 1); });
                    r.value = (m.for_disc ? r.value : "For another disc") + "   " + contents(m);
                    r.enabled = true;
                    if (!m.for_disc) r.change = nullptr;
                    r.press = [this, id = m.id] { mod_ = id, message_.clear(), list_row_ = rows_.selected, list_first_ = rows_.scroll.first, rows_.selected = 0, rows_.scroll.first = 0; }, r.press_hint = "open";
                    const bool readonly_mod = m.root.rfind("romfs:/", 0) == 0 || m.root.rfind("dlc2:/", 0) == 0;
                    if (!readonly_mod)
                        r.other = [this, a, id = m.id] { ask_remove(*a, id); }, r.other_hint = "remove";
                }
    }

    static std::vector<settings::ModPlace> places(App& app) {
        std::vector<settings::ModPlace> out;
        for (const gt3r::ModInfo& m : app.vfs()->mods()) out.push_back({m.id, m.priority});
        settings::sort_places(out);
        return out;
    }

    const gt3r::ModInfo* find(App& app, const std::string& id) const {
        if (app.vfs())
            for (const gt3r::ModInfo& m : app.vfs()->mods())
                if (m.id == id) return &m;
        return nullptr;
    }

    // One mod's page.
    void mod(App& app) {
        App* a = &app;
        const gt3r::ModInfo* m = find(app, mod_);
        if (!m) {
            mod_.clear();
            return mods(app);
        }
        page_title_ = m->name;
        rows_.heading(m->version.empty() ? m->name : m->name + "  " + m->version);
        const std::string id = m->id;
        if (m->for_disc) rows_.choice("In the game", {"Not used", "Used"}, m->enabled, [a, id](size_t i) { a->set_mod_enabled(id, i == 1); });
        else {
            std::string discs;
            for (const std::string& d : m->discs) discs += (discs.empty() ? "" : ", ") + d;
            rows_.info("For the discs", discs);
        }
        const bool from_dlc2 = m->root.rfind("dlc2:/", 0) == 0;
        const bool builtin = from_dlc2 || m->root.rfind("romfs:/", 0) == 0;
        const std::vector<settings::ModPlace> all = places(app);
        size_t at = 0;
        for (size_t i = 0; i < all.size(); ++i)
            if (all[i].id == id) at = i;
        if (!builtin && at > 0) rows_.action("Move up", "over " + name_of(app, all[at - 1].id), "move", [this, a, all, at] { reorder(*a, all, at, -1); });
        if (!builtin && at + 1 < all.size()) rows_.action("Move down", "under " + name_of(app, all[at + 1].id), "move", [this, a, all, at] { reorder(*a, all, at, 1); });
        if (from_dlc2) rows_.info(tr("Location", "位置", "位置", "場所"), tr("Installed via Switch DLC2", "已通过 Switch 高清贴图 DLC2 安装", "已透過 Switch 高畫質貼圖 DLC2 安裝", "Switch DLC2 としてインストール済み"));
        else if (builtin) rows_.info(tr("Location", "位置", "位置", "場所"), tr("Built into NSP RomFS", "内置于大 NSP RomFS", "內建於大 NSP RomFS", "NSP RomFS 内蔵"));
        else {
            rows_.action("Its folder", m->root, "open it", [this, a, root = m->root] { show(*a, root); });
            rows_.action("Remove", "", "remove it", [this, a, id] { ask_remove(*a, id); });
        }
        rows_.info("Holds", contents(*m));
        if (!m->author.empty()) rows_.info("By", m->author);
        for (const std::string& line : Ui::wrap(m->description, 560)) rows_.info(line, "");
        mod_makers(app, *m);
        mod_cars(app, *m);
        mod_events(app, *m);
        if (!m->liveries.empty()) rows_.info("Liveries of mods are not read by this game yet", "");
    }
    // A mod's events (formats/db/mod_events.h): each one's title and hall, or why it is not in the game, and what of its file
    // this game does otherwise or leaves out.
    void mod_events(App& app, const gt3r::ModInfo& m) {
        if (m.events.empty()) return;
        rows_.heading("Its events");
        db::SpecDb* sdb = m.active() ? app.db() : nullptr;
        if (!sdb) {
            rows_.info(count_text(m.events.size(), "event", "events"), m.active() ? "the disc's car database is not read" : "not used");
            return;
        }
        if (sdb->prologue()) {
            rows_.info(count_text(m.events.size(), "event", "events"), "Gran Turismo 4 Prologue takes no mod events");
            return;
        }
        const db::ModEvents& events = sdb->mod_events();
        // A dealer's maker as the disc names it ("Ford"), for a one-make event's line.
        std::map<std::string, std::string> makers;
        try {
            for (const auto& car : CarCatalog::of(app)->cars())
                if (!car.maker_key.empty() && !car.maker.empty()) makers.emplace(car.maker_key, car.maker);
        } catch (const std::exception&) {
        }
        for (const db::ModEventStatus& e : events.statuses()) {
            if (e.mod != m.id) continue;
            const db::ModEventSeries* s = e.loaded() ? events.series_of(e.series + "_0000") : nullptr;
            std::string name = s ? s->title : e.file.substr(e.file.find_last_of("/\\") + 1);
            std::string where = e.error;
            if (s) {
                const auto maker = makers.find(db::mod_event_dealer(s->league));
                where = db::mod_event_destination(s->league, maker != makers.end() ? maker->second : std::string()) + ", " +
                        count_text(s->races.size(), "race", "races");
            }
            rows_.info(name, e.loaded() && !e.warnings.empty() ? where + "; " + e.warnings.front() : where);
            if (e.loaded())
                for (size_t i = 1; i < e.warnings.size() && i < 6; ++i) rows_.info("", e.warnings[i]);
        }
    }
    // A mod's makers (formats/db/mod_makers.h): each one's name, or why it is not in the game.
    void mod_makers(App& app, const gt3r::ModInfo& m) {
        if (m.makers.empty()) return;
        rows_.heading("Its makers");
        db::SpecDb* sdb = m.active() ? app.db() : nullptr;
        if (!sdb) {
            rows_.info(count_text(m.makers.size(), "maker", "makers"), m.active() ? "the disc's car database is not read" : "not used");
            return;
        }
        if (sdb->prologue()) {
            rows_.info(count_text(m.makers.size(), "maker", "makers"), "Gran Turismo 4 Prologue takes no mod makers");
            return;
        }
        for (const db::ModMakers::Status& s : sdb->mod_makers().statuses()) {
            if (s.mod != m.id) continue;
            const db::ModMakerDef* def = s.error.empty() ? sdb->mod_makers().by_key(s.key) : nullptr;
            const bool replaced = s.error.empty() && def && def->file != s.file; // (a later mod's file of the same key)
            rows_.info(s.name.empty() ? s.key : s.name, !s.error.empty() ? s.error : replaced ? "replaced by " + def->mod + "'s" : s.warnings.empty() ? "in the game" : "in the game; " + s.warnings.front());
            if (s.error.empty())
                for (size_t i = 1; i < s.warnings.size() && i < 4; ++i) rows_.info("", s.warnings[i]);
        }
    }
    // A mod's cars (formats/db/mod_cars.h): each one's name, or why it is not in the game.
    void mod_cars(App& app, const gt3r::ModInfo& m) {
        if (m.cars.empty()) return;
        rows_.heading("Its cars");
        db::SpecDb* sdb = m.active() ? app.db() : nullptr;
        if (!sdb) {
            rows_.info(count_text(m.cars.size(), "car", "cars"), m.active() ? "the disc's car database is not read" : "not used");
            return;
        }
        if (sdb->prologue()) {
            rows_.info(count_text(m.cars.size(), "car", "cars"), "Gran Turismo 4 Prologue takes no mod cars");
            return;
        }
        for (const db::ModCarStatus& c : sdb->mod_cars().statuses()) {
            if (c.mod != m.id) continue;
            rows_.info(c.name.empty() ? c.label : c.name, c.loaded() ? (c.warnings.empty() ? "in the game" : "in the game; " + c.warnings.front()) : c.error);
            if (c.loaded())
                for (size_t i = 1; i < c.warnings.size() && i < 4; ++i) rows_.info("", c.warnings[i]);
        }
    }

    std::string name_of(App& app, const std::string& id) const {
        const gt3r::ModInfo* m = find(app, id);
        return m ? m->name : id;
    }

    void reorder(App& app, const std::vector<settings::ModPlace>& all, size_t at, int direction) {
        for (const settings::ModPlace& p : settings::move_mod(all, at, direction)) {
            const std::string path = app.mods_dir() + "/" + p.id + "/mod.ini";
            const std::optional<Bytes> was = gt3r::read_host_file(path);
            const std::string text = settings::with_priority(was ? std::string_view(reinterpret_cast<const char*>(was->data()), was->size()) : std::string_view(), p.priority);
            if (!gt3r::write_host_file(path, gt3r::ByteSpan(reinterpret_cast<const u8*>(text.data()), text.size()))) return say("It could not be written: " + path, true);
        }
        app.rescan_mods();
    }

    void ask_remove(App& app, const std::string& id) {
        App* a = &app;
        const gt3r::ModInfo* m = find(app, id);
        if (!m) return;
        question_.ask("Remove " + m->name + "?", {"Its folder and everything in it is deleted:", Ui::elide(m->root, 340)}, "Remove", "Keep", [this, a, id] {
            std::string error;
            a->course_ahead().forget(); // (it may be reading the mod's files)
            if (gt3r::remove_mod_folder(a->mods_dir(), id, &error)) say("Removed.");
            else say(error, true);
            mod_.clear();
            a->rescan_mods();
        });
    }

    void install(App& app, const std::string& path) {
        if (job_ || dump_.running()) return;
        page_ = kMods, mod_.clear(), on_tabs_ = false;
        say("");
        job_ = std::make_unique<InstallJob>(path, app.mods_dir(), app.data_dir() + "mods-staging");
    }

    void register_pack(App& app, const std::string& picked) {
        if (job_ || dump_.running() || !app.disc() || !app.vfs()) return;
        std::string error;
        const auto serial = gt3r::texture_pack::pcsx2_serial(app.disc()->info().serial);
        const auto id = gt3r::texture_pack::register_pcsx2_pack(app.mods_dir(), picked, serial, error);
        if (id.empty()) return say(error, true);
        app.config().set(app.vfs()->mods_section(), id, "on");
        app.save_config();
        app.rescan_mods();
        say("Texture pack added.");
    }

    static std::string dump_dir(App& app) { return app.data_dir() + "textures/" + app.disc()->info().key; }

    void poll(App& app) {
        std::string path, error;
        if (archive_.take(path, error)) {
            if (!error.empty()) say(error, true);
            else if (!path.empty()) install(app, path);
        }
        if (pack_picking_) {
            if (const auto answer = gt3r::platform::take_folder_pick()) {
                pack_picking_ = false;
                using Kind = gt3r::platform::FolderAnswer::Kind;
                if (answer->kind == Kind::Picked) register_pack(app, answer->path);
                else if (answer->kind != Kind::Cancelled) say("Could not keep access to the selected folder.", true);
            }
        }
        if (dump_.finished()) {
            std::string message = dump_.message();
            const bool ok = dump_.ok();
            dump_.close(app);
            say(message, !ok);
        }
        if (!job_) return;
        switch (job_->stage()) {
        case InstallJob::Stage::Planned: {
            if (question_.open() || asked_) break;
            const gt3r::ModArchivePlan& plan = job_->plan();
            bool replaces = false;
            std::vector<std::string> lines;
            for (const gt3r::ArchiveMod& m : plan.mods) {
                replaces = replaces || m.replaces;
                if (lines.size() < 6) lines.push_back(m.name + (m.version.empty() ? "" : " " + m.version) + (m.replaces ? "  (replaces " + (m.installed_version.empty() ? std::string("the one there") : m.installed_version) + ")" : ""));
            }
            if (!replaces) {
                job_->install();
                break;
            }
            asked_ = true;
            question_.ask("Replace what is installed?", lines, "Replace", "Cancel", [this] { job_->install(), asked_ = false; });
            break;
        }
        case InstallJob::Stage::Done: {
            std::string names;
            for (const gt3r::ArchiveMod& m : job_->plan().mods) names += (names.empty() ? "" : ", ") + m.name;
            job_.reset();
            app.rescan_mods();
            say("Installed: " + names);
            break;
        }
        case InstallJob::Stage::Failed:
            say("Not installed: " + job_->error(), true);
            job_.reset();
            break;
        default: break;
        }
        if (job_ && asked_ && !question_.open() && job_->stage() == InstallJob::Stage::Planned) job_.reset(), asked_ = false; // (cancelled)
    }

    struct Known {
        std::string path;
        bool there = false;
        std::optional<gt3r::platform::DiscRecord> record;
        bool from_folder = false;
    };

    bool scripted_ = false;
    int page_ = 0, list_row_ = 0, list_first_ = 0;
    bool on_tabs_ = false, look_again_ = true, discs_known_ = false, message_bad_ = false, previewing_ = false, asked_ = false;
    bool bench_results_ = false, bench_running_ = false; // (the benchmark's results page; a run seen going)
    std::string page_title_, select_label_; // a sub-page's name in the title; the row to select when the page is built next
    bool song_list_ = false, music_picking_ = false, music_refused_ = false; // (Your music)
    PageRows rows_;
    UiRect tabs_[kPages];
    PageQuestion question_;
    std::vector<Known> discs_;
    FileWindow archive_;
    // The save folder as the page shows it (looked at again when it changes).
    struct SavesView {
        std::string folder, shown;
        bool reachable = true;
    } saves_view_;
    bool save_picking_ = false;
    bool pack_picking_ = false;
    std::unique_ptr<InstallJob> job_;
    TextureDump dump_;
    std::string install_, message_, mod_;
    // Your cameras: the camera whose page is open (0: the list), one to select in the list, a new one the editor may save.
    int camera_page_ = 0, select_camera_ = 0, new_camera_ = 0;
    FileWindow camera_file_;
    bool camera_import_ = false;
    std::vector<gt3r::race::CustomCamera> camera_export_;
    int naming_id_ = 0;
    TextField name_field_;
};

} // namespace

std::unique_ptr<Screen> make_settings_screen(App& app, int page, const std::string& install) { return std::make_unique<SettingsScreen>(app, page, install); }

} // namespace gt4r
