// The app's settings: the display, the sound, the controls, the discs and saved games, the mods. The game's own Options keep the
// game's own settings (volumes, units, the race display, the picture, the aids, the button configurations). Kept in config.ini and
// applied at once, except where a row says when.

#include "gt4r/app/app.h"
#include "gt4r/app/ui_lang.h"
#include "gt4r/app/car_picker.h"
#include "gt4r/campaign/campaign.h"
#include "gt4r/formats/db/mod_cars.h"
#include "gt4r/formats/db/mod_events.h"
#include "gt4r/formats/db/mod_makers.h"
#include "gt4r/app/app_identity.h"
#include "platform/device_test_process.h"
#include "gt4r/app/online.h"
#include "gt4r/app/screen_saves.h"
#include "gt4r/app/settings_vr.h"
#include "gt4r/app/page.h"
#include "gt4r/app/sound_editor.h"
#include "gt4r/app/presence.h"
#include "gt4r/app/text_field.h"
#include "gt4r/app/updates.h"
#include "gt4r/app/texture_dump.h"
#include "gt4r/input/player_controls.h"
#include "gt4r/settings/mod_files.h"
#include "disc/disc.h"
#include "formats/pcsx2_textures.h"
#include "race/custom_cameras.h"

#include "app/frame_rate_choices.h"
#include "app/overlay_settings.h"
#include "base/build_info.h"
#include "base/file.h"
#include "base/engine_handoff.h"
#include "base/log.h"
#include "base/log_file.h"
#include "gt3r_version.h"
#include "gt4r_version.h"
#include "platform/document_tree.h"
#include "platform/music_folder.h"
#include "platform/render_scale.h"
#include "platform/user_files.h"
#include "render/mod_shaders.h"
#include "vfs/mod_archive.h"
#include "app/mod_browser.h"
#include "app/mod_settings_editor.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <map>
#include <set>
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
    gt3r::FrameRateMenu frame_rates_;

public:
    enum Page { kDisplay, kAudio, kControls, kViews, kDisc, kMods, kTouch, kPages };
    static_assert(int(kDisplay) == kDisplayPage && int(kMods) == kModsPage && int(kDisc) == kDiscPage);

    SettingsScreen(App& app, int page, std::string install) : scripted_(app.scripted()), page_(std::clamp(page, 0, int(kPages) - 1)), install_(std::move(install)) {}

    bool landscape_ui() const override { return true; }
    bool menu_input_any_device() const override { return true; }
    // (nothing is taken in while a job reads the disc or the mods)
    bool takes_dropped_file(const std::string& path) const override { return dump_.running() || job_ || is_zip(path); }
    static bool is_zip(const std::string& path) { return path.size() > 4 && gt3r::to_lower(path.substr(path.size() - 4)) == ".zip"; }

    void on_event(App& app, const SDL_Event& e) override {
        if (editor_.active()) return editor_.event(e);
        if (browser_.active()) return browser_.event(e);
        if (name_field_.active()) return name_field_.event(e);
        if (!sub_page() && !rows_.choosing() && !question_.open() && !job_ && !dump_.running()) {
            const bool was_focused = sections_.focused;
            if (int d = sections_.key_event(e, app.menu())) return turn_by(app, d, sections_.focused);
            if (was_focused && !sections_.focused) rows_.reveal();
        }
        if (e.type == SDL_EVENT_DROP_FILE && e.drop.data && is_zip(e.drop.data)) install(app, e.drop.data);
        // (back from a file manager: what was copied in or taken away)
        if (e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) look_again_ = true;
    }

    void update(App& app, double seconds) override {
        if (editor_.active()) {
            const auto result = editor_.update(app.menu(), app.pointer(), app.menu_dt());
            if (result != gt3r::ModSettingsEditor::Result::Editing) {
                if (result == gt3r::ModSettingsEditor::Result::Saved && mod_.empty()) focus_mod_ = editor_.folder;
                if (!editor_.message.empty()) say(editor_.message, result == gt3r::ModSettingsEditor::Result::Failed);
                build(app);
            }
            return;
        }
        if (browser_.active()) {
            if (browser_.update(app.menu(), app.pointer(), app.menu_dt())) {
                app.rescan_mods(&browser_.scanned);
                build(app);
            }
            return;
        }
        if (editing_sound_) sound_editor_->update(seconds);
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
            for (const auto& a : app.pointer())
                if (a.kind == Pointer::Kind::Click && stop_.contains(a.x, a.y)) dump_.cancel();
            return;
        }
        build(app);
        if (rows_.choosing()) {
            rows_.update(app);
            return build(app);
        }
        if (!sub_page()) {
            const int next = sections_.input(app.pointer(), app.menu_dt());
            if (next >= 0 && next < (app.touch_ui() ? kPages : kTouch)) return turn_to(app, page_at(app, next));
        }
        if (m.pressed(PadButton::Triangle)) {
            back(app);
            return build(app); // (the page it came back to, drawn this frame)
        }
        if (!sub_page() && (m.pressed(PadButton::L1) || m.pressed(PadButton::R1)))
            return turn_by(app, m.pressed(PadButton::R1) ? 1 : -1, false);
        if (sections_.focused) {
            if (m.vertical()) return turn_by(app, m.vertical(), true);
            if (m.horizontal() > 0 || m.pressed(PadButton::Cross)) {
                sections_.focused = false;
                return rows_.reveal();
            }
            if (app.pointer().empty()) return;
            for (const Pointer& a : app.pointer())
                if (a.kind == Pointer::Kind::Click) sections_.focused = false;
        }
        if (m.pressed(PadButton::L2) && !selected_mod_.empty()) return configure_mod(app, selected_mod_);
        const PageRows::Done done = rows_.update(app);
        if (done.above && !sub_page()) sections_.focused = true;
        build(app);
    }

    void render(App& app, Ui& ui) override {
        if (editor_.active()) return editor_.draw(ui);
        if (browser_.active()) return browser_.draw(ui);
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
            tr("Touch", "触控", "觸控", "タッチ"),
        };
        const bool sub = sub_page();
        page_header(app, ui, sub ? page_title_ : std::string(tr("Settings", "系统设置", "系統設定", "設定")), "GT4 Revisited " GT4R_VERSION,
                    sub ? tab_names[page_] : tr("Back", "返回", "返回", "戻る"));
        UiRect area = gt3r::menu_body(ui);
        if (!sub) {
            const size_t count = app.touch_ui() ? kPages : kTouch;
            const char* names[kPages];
            for (size_t i = 0; i < count; ++i) names[i] = tab_names[page_at(app, int(i))];
            area = sections_.draw(ui, area, {names, count}, section(app));
        }
        if (name_field_.active()) area = gt3r::menu_message(ui, area, name_field_.text + "_");
        else if (editing_sound_ && !sound_editor_->message().empty())
            area = gt3r::menu_message(ui, area, sound_editor_->message(), sound_editor_->error());
        else if (!message_.empty()) area = gt3r::menu_message(ui, area, message_, message_bad_);
        else if (page_ == kMods && !editing_sound_ && mod_.empty() && app.vfs() && app.vfs()->mods().empty())
            area = gt3r::menu_message(ui, area, tr("No mods installed.", "尚未安装任何 Mod / 画质包。", "尚未安裝任何 Mod / 畫質包。", "Mod はインストールされていません。"));
        rows_.render(ui, area, !sections_.focused);
        std::string hint = sections_.focused
            ? std::string(tr("{Up/Down} Section   {Cross} Open", "{Up/Down} 选择分区   {Cross} 打开", "{Up/Down} 選擇分區   {Cross} 開啟", "{Up/Down} セクション   {Cross} 開く"))
            : rows_.hint();
        if (!sections_.focused && !selected_mod_.empty()) hint += tr("   {L2} Settings", "   {L2} Mod设置", "   {L2} Mod設定", "   {L2} 設定");
        const bool keyboard = Ui::prompts_keyboard() && !sub;
        const auto cycle = sub ? "" : keyboard
            ? tr("   {L1|Tab} Next section", "   {L1|Tab} 下一分区", "   {L1|Tab} 下一分區", "   {L1|Tab} 次のセクション")
            : tr("   {L1} {R1} Section", "   {L1} {R1} 切换分区", "   {L1} {R1} 切換分區", "   {L1} {R1} セクション");
        ui.footer(hint + cycle + (keyboard && !sections_.focused
            ? tr("   {Triangle|Escape} Sections", "   {Triangle|Escape} 分区列表", "   {Triangle|Escape} 分區列表", "   {Triangle|Escape} セクション一覧")
            : tr("   {Triangle} Back", "   {Triangle} 返回", "   {Triangle} 返回", "   {Triangle} 戻る")));
        rows_.overlay(ui);
        if (job_ && (job_->stage() == InstallJob::Stage::Reading || job_->stage() == InstallJob::Stage::Installing))
            work(ui, job_->stage() == InstallJob::Stage::Reading ? tr("Reading the archive", "正在读取压缩包", "正在讀取壓縮檔", "アーカイブを読込中") : tr("Installing", "正在安装", "正在安裝", "インストール中"), job_->progress());
        if (dump_.running())
            work(ui, std::string(tr("Saving the textures (", "正在导出贴图 (", "正在匯出貼圖 (", "テクスチャを保存中 (")) + std::to_string(dump_.saved()) + ")", dump_.progress(), tr("{Triangle}: stop", "{Triangle}: 停止", "{Triangle}: 停止", "{Triangle}: 中止"));
        if (question_.open()) question_.render(ui);
    }

private:
    // Keep the public page numbers stable for launch shortcuts.
    static constexpr Page kTouchOrder[] = {kDisplay, kAudio, kControls, kTouch, kViews, kDisc, kMods};
    int section(App& app) const {
        if (app.touch_ui())
            for (int i = 0; i < kPages; ++i)
                if (kTouchOrder[i] == page_) return i;
        return page_;
    }
    // A sub-page (a camera's, the song list, the benchmark's results, a mod's): its own page under its tab, back one step to it.
    bool sub_page() const {
        return (page_ == kViews && camera_page_) || (page_ == kAudio && song_list_) || (page_ == kDisplay && bench_results_) ||
               (page_ == kMods && (editing_sound_ || !mod_.empty()));
    }

    static int page_at(App& app, int index) { return app.touch_ui() ? int(kTouchOrder[index]) : index; }
    void turn_by(App& app, int delta, bool keep_tabs) {
        const int count = app.touch_ui() ? kPages : kTouch;
        turn_to(app, page_at(app, (section(app) + delta + count) % count), keep_tabs);
    }
    void turn_to(App& app, int page, bool keep_tabs = false) {
        if (page == page_) {
            sections_.focused = keep_tabs;
            return;
        }
        stop_preview(app);
        page_ = page, mod_.clear(), message_.clear(), song_list_ = false, bench_results_ = false, camera_page_ = 0;
        rows_.selected = 0, rows_.scroll.first = 0;
        sections_.focused = keep_tabs;
        look_again_ = page == kMods || page == kDisc;
        rows_.reveal();
        build(app);
    }
    void back(App& app) {
        if (editing_sound_) {
            if (sound_editor_->busy()) return;
            sound_editor_->stop();
            editing_sound_ = false;
            rows_.selected = list_row_, rows_.scroll.first = list_first_;
            return;
        }
        if (camera_page_) { // a camera's page: back to the list, at it
            select_camera_ = std::exchange(camera_page_, 0);
            return;
        }
        if (song_list_) { // (back at its row)
            song_list_ = false, rows_.selected = 0, rows_.scroll.first = 0, select_label_ = song_list_row_label();
            return;
        }
        if (bench_results_) {
            bench_results_ = false, rows_.selected = 0, rows_.scroll.first = 0, select_label_ = bench_row_label();
            return;
        }
        if (!mod_.empty()) {
            focus_mod_ = mod_;
            mod_.clear(), message_.clear();
            rows_.selected = list_row_, rows_.scroll.first = list_first_;
            return;
        }
        stop_preview(app);
        app.pop();
    }
    void say(std::string text, bool bad = false) { message_ = std::move(text), message_bad_ = bad; }

    void work(Ui& ui, const std::string& what, float done, const char* hint = nullptr) {
        const auto& p = ui.palette();
        const auto s = ui.safe();
        const float w = std::min(390.0f, s.w - 20), h = hint ? 124.0f : 80.0f;
        const float x = s.x + (s.w - w) / 2, y = s.y + (s.h - h) / 2;
        ui.fill(0, 0, ui.width(), ui.height(), Color{0, 0, 0, 170});
        ui.fill(x, y, w, h, p.panel);
        ui.label({x + 15, y, w - 30, 48}, what, 17, p.ink);
        ui.bar(x + 15, y + 52, w - 30, 5, done, p.bright);
        if (hint) {
            stop_ = {x + w - 117, y + 69, 105, 48};
            gt3r::menu_button(ui, stop_, ui.touch() ? tr("Stop", "停止", "停止", "中止") : tr("{Triangle} Stop", "{Triangle} 停止", "{Triangle} 停止", "{Triangle} 中止"));
        }
    }

    void build(App& app) {
        rows_.rows.clear();
        page_title_.clear();
        selected_mod_.clear();
        pages(app);
        focus_mod_.clear();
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
        case kTouch: return touch(app);
        case kViews: return views(app);
        case kDisc: return disc(app);
        default:
            if (editing_sound_) {
                page_title_ = tr("Car sound editor", "车辆声浪编辑器", "車輛聲浪編輯器", "エンジン音エディター");
                return sound_editor_->build(app, rows_, question_);
            }
            // Both the list and a mod's details show counts, including for disabled mods after a rescan.
            if (app.vfs()) app.vfs()->list_textures();
            // Campaigns live outside the shared engine's list of add-ons.
            // Scan manifests once per change, including disabled packs.
            if (app.vfs() && app.disc() && mods_seen_ != app.mods_generation()) {
                campaigns_ = campaign::discover(app.vfs()->mods(), app.disc()->info());
                check_mod_formats(app);
                mods_seen_ = app.mods_generation();
            }
            return mod_.empty() ? mods(app) : mod(app);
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
            PageRow& mr = rows_.choice(tr("Menu aspect", "菜单画面比例", "選單畫面比例", "メニュー画面比率"),
                                       {tr("16:9 Widescreen", "16:9 宽屏（推荐）", "16:9 寬螢幕（推薦）", "16:9 ワイド（推奨）"),
                                        tr("4:3 Classic", "4:3 原版", "4:3 原版", "4:3 クラシック")},
                                       v.menu_aspect == settings::MenuAspect::Classic ? 1 : 0,
                                       [set](size_t i) { set([&](auto& n) { n.menu_aspect = i == 1 ? settings::MenuAspect::Classic : settings::MenuAspect::Wide; }); });
            if (v.menu_aspect == settings::MenuAspect::Wide && v.aspect == Aspect::Classic)
                mr.tag = tr("4:3 when aspect is 4:3", "画面比例为 4:3 时保持 4:3", "畫面比例為 4:3 時保持 4:3", "画面比率4:3時は4:3");
            // (Side by side needs a picture of 16:9 or wider: at 4:3 the halves are one above the other.)
            PageRow& r = rows_.choice(tr("Two-player split", "双人分屏", "雙人分割畫面", "2P画面分割"),
                                      {tr("Top and bottom", "上下分屏", "上下分割", "上下分割"), tr("Side by side", "左右分屏", "左右分割", "左右分割")}, v.split_side_by_side,
                                      [set](size_t i) { set([&](auto& n) { n.split_side_by_side = i == 1; }); });
            if (v.split_side_by_side && v.aspect == Aspect::Classic) r.tag = tr("top and bottom at 4:3", "4:3 时强制上下", "4:3 時強制上下", "4:3時は上下分割");
            PageRow& sp = rows_.choice(tr("Split-screen 60 FPS boost", "双人分屏 60 帧优化", "雙人分屏 60 幀最佳化", "2P分割 60FPS優先"),
                                       {tr("Off", "关闭", "關閉", "オフ"), tr("On", "开启", "開啟", "オン")}, v.split_performance ? 1 : 0,
                                       [set](size_t i) { set([&](auto& n) { n.split_performance = i == 1; }); });
            if (v.split_performance) sp.tag = tr("reduced 2P effects for 60 FPS", "分屏适度降画质稳60帧", "分屏適度降畫質穩60幀", "2P時の描画を軽量化");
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
        auto rates = frame_rates_.choices(app.window(), v.frame_rate_target);
        rows_.choice(tr("Frame rate target", "帧率目标", "幀率目標", "目標フレームレート"), std::move(rates.labels), rates.selected,
                     [set, targets = std::move(rates.targets)](size_t i) { set([&](auto& n) { n.frame_rate_target = targets.at(i); }); });
#if defined(SDL_PLATFORM_ANDROID) && !GT3R_XR
        // ([video] thermal: the frame rate stepped down as the device warms and back up as it cools; app/app_thermal.cpp)
        rows_.choice(tr("Thermal control", "温控降频", "溫控降頻", "サーマル制御"),
                     {tr("Automatic", "自动", "自動", "自動"), tr("Off", "关闭", "關閉", "オフ")}, !v.thermal,
                     [set](size_t i) { set([&](auto& n) { n.thermal = i == 0; }); });
#endif
        rows_.choice(tr("Frame rate counter", "帧率显示 (FPS)", "幀率顯示 (FPS)", "FPSカウンター"),
                     {tr("Hidden", "隐藏", "隱藏", "非表示"), tr("Shown", "显示", "顯示", "表示")}, v.show_fps, [set](size_t i) { set([&](auto& n) { n.show_fps = i == 1; }); });
        rows_.slider(tr("Gamma", "伽马亮度", "伽瑪亮度", "ガンマ"), v.gamma, gt3r::render::kGammaMin, gt3r::render::kGammaMax, gt3r::render::kGammaStep,
                     [](float g) {
                         char b[32];
                         std::snprintf(b, sizeof b, "%.2f", double(g));
                         return std::string(b);
                     },
                     [set](float g) { set([&](auto& n) { n.gamma = gt3r::render::gamma_changes(g) ? g : 1.0f; }); });
        PageRow& gamma = rows_.rows.back();
        gamma.other = [set] { set([](auto& n) { n.gamma = 1.0f; }); }, gamma.other_hint = tr("Reset gamma", "重置伽马", "重設伽瑪", "ガンマをリセット");
        gamma.enabled = app.gpu() != nullptr;

        // The device test (app/device_test.cpp): what Automatic means on this device for anti-aliasing, tire smoke, car detail
        // and the 3D resolution, measured in a copy of the game.
        if (gt3r::platform::device_test_available()) {
            const App::DeviceTestStatus t = app.device_test_status();
            const std::string value = t.running ? tr("Running", "运行中", "執行中", "実行中")
                                    : t.done    ? tr("Done", "已完成", "已完成", "完了")
                                    : t.failed  ? tr("Failed", "失败", "失敗", "失敗")
                                    : t.stopped ? tr("Stopped", "已停止", "已停止", "中止")
                                                : tr("Uses its own settings", "自动检测最佳设置", "自動偵測最佳設定", "自動設定を測定");
            const bool results = app.device_test_result() != nullptr;
            PageRow& r = rows_.action(bench_row_label(), value, results ? tr("results", "查看结果", "檢視結果", "結果") : tr("run", "运行", "執行", "実行"), [this, &app, results] {
                if (results) open_bench_results();
                else app.start_device_test();
            });
            r.enabled = app.gpu() != nullptr && app.disc() && !t.running;
        }
        const std::vector<int> levels = app.gpu() ? app.gpu()->msaa_levels() : std::vector<int>{1, 2, 4, 8};
        const int in_use = app.gpu() ? app.gpu()->msaa() : app.msaa();
        const auto level_name = [](int n) { return n > 1 ? std::to_string(n) + "x MSAA" : std::string(tr("None", "关闭", "關閉", "なし")); };
        // (Automatic names the level it draws: one the GPU lacks is the next lower, 2x is 4x: GpuContext::set_msaa)
        int automatic_msaa = std::atoi(app.automatic_value("msaa", std::to_string(gt3r::platform::default_msaa(gt3r::platform::is_mobile()))).c_str());
        const auto offers = [&levels](int n) { return std::find(levels.begin(), levels.end(), n) != levels.end(); };
        if (automatic_msaa == 2 && !offers(2) && offers(4)) automatic_msaa = 4;
        std::vector<std::string> names{""};
        size_t at = 0;
        int automatic_level = 1;
        for (size_t i = 0; i < levels.size(); ++i) {
            names.push_back(level_name(levels[i]));
            if (in_use >= levels[i]) at = i + 1;
            if (automatic_msaa >= levels[i]) automatic_level = levels[i];
        }
        names[0] = std::string(tr("Automatic (", "自动（", "自動（", "自動（")) + level_name(automatic_level) + tr(")", "）", "）", "）");
        rows_.choice(tr("Anti-aliasing", "抗锯齿 (MSAA)", "抗鋸齒 (MSAA)", "アンチエイリアス"), names, v.msaa ? at : 0, [set, levels](size_t i) {
            set([&](auto& n) { n.msaa = i ? std::optional<int>(levels[i - 1]) : std::nullopt; });
        }).enabled = app.gpu() != nullptr;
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
        const auto [picture_w, picture_h] = settings::race_picture_pixels(v.aspect, pw, ph); // (a split screen's views share it)
        for (const settings::Resolution& r : sizes) {
            const std::string label = settings::resolution_name(r, picture_w, picture_h); // (its pixels beside the percent)
            if (!r.scale && label.rfind("Automatic (", 0) == 0 && label.size() > 12 && label.back() == ')')
                names.push_back(std::string(tr("Automatic (", "自动（", "自動（", "自動（")) +
                                label.substr(11, label.size() - 12) + tr(")", "）", "）", "）"));
            else names.push_back(label);
        }
        rows_.choice(tr("3D resolution", "3D 渲染分辨率", "3D 渲染解析度", "3D解像度"), names, settings::resolution_index(sizes, v.render_scale), [set, sizes](size_t i) { set([&](auto& n) { n.render_scale = sizes[i].scale; }); }).enabled = app.gpu() != nullptr;
        std::string lowered = tr("Lowered when the GPU is too slow", "开启（稳锁 60 FPS）", "開啟（穩鎖 60 FPS）", "オン（60fps維持）");
        if (const auto* d = app.dynamic_scale()) lowered += " (" + settings::percent(d->scale()) + ")";
        rows_.choice(tr("Dynamic resolution", "动态分辨率", "動態解析度", "動的解像度"), {tr("Never lowered", "关闭", "關閉", "オフ"), lowered}, v.dynamic_resolution, [set](size_t i) { set([&](auto& n) { n.dynamic_resolution = i == 1; }); }).enabled = app.gpu() != nullptr;
        // The tire smoke on the courses whose data divides its picture: at the view's size (Full), or a quarter of its width and
        // height (Reduced).
        const bool smoke_smaller = app.automatic_value("smoke_picture", settings::smaller_smoke(settings::SmokePicture::Automatic, gt3r::platform::is_mobile()) ? "smaller" : "full") == "smaller";
        const std::string smoke_auto = smoke_smaller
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
            const auto auto_now = gt3r::render::reflections_now(settings::CarReflections::Automatic, mobile, stencil, supported);
            const std::vector<std::string> refl_choices = {
                auto_now == gt3r::render::ReflectionsNow::PerPixel
                    ? tr("Automatic (per pixel)", "自动（逐像素）", "自動（逐像素）", "自動（ピクセル単位）")
                    : auto_now == gt3r::render::ReflectionsNow::PerPixelAfterRestart
                          ? tr("Automatic (per pixel after a restart)", "自动（重启后逐像素）", "自動（重啟後逐像素）", "自動（再起動後ピクセル単位）")
                          : tr("Automatic (per triangle)", "自动（逐三角面）", "自動（逐三角面）", "自動（ポリゴン単位）"),
                tr("Per pixel", "逐像素", "逐像素", "ピクセル単位"),
                tr("Per triangle", "逐三角面（推荐）", "逐三角面（推薦）", "ポリゴン単位（推奨）"),
            };
            PageRow& r = rows_.choice(tr("Car reflection method", "车身反射计算", "車身反射計算", "車体反射方式"),
                                      refl_choices, size_t(v.car_reflections),
                                      [set](size_t i) { set([&](auto& n) { n.car_reflections = settings::CarReflections(i); }); });
            r.enabled = app.gpu() != nullptr;
            if (v.car_reflections == settings::CarReflections::PerPixel) {
                switch (gt3r::render::reflections_now(v.car_reflections, mobile, stencil, supported)) {
                case gt3r::render::ReflectionsNow::PerTriangle:
                    r.tag = tr("drawn per triangle: this GPU has no stencil", "当前按逐三角面绘制：此 GPU 无模板缓冲",
                               "目前依逐三角面渲染：此 GPU 無模板緩衝", "ポリゴン単位で描画中：ステンシル非対応");
                    break;
                case gt3r::render::ReflectionsNow::PerPixelAfterRestart:
                    r.tag = tr("takes effect after a restart", "重启后生效", "重啟後生效", "再起動後に有効");
                    break;
                default: break;
                }
            }
        }
        // The course's solid scenery drawn grouped (less GPU and driver time on phones and tablets) or in the game's order.
        rows_.choice(tr("Scenery draw order", "场景绘制排序", "場景渲染排序", "背景描画順"),
                     {gt3r::platform::is_mobile() ? tr("Automatic (grouped)", "自动（分组）", "自動（分組）", "自動（グループ）")
                                                  : tr("Automatic (game's order)", "自动（原版顺序）", "自動（原版順序）", "自動（ゲーム順）"),
                      tr("Grouped", "分组优化（推荐）", "分組優化（推薦）", "グループ化（推奨）"),
                      tr("Game's order", "原版顺序", "原版順序", "ゲーム順")},
                     size_t(v.scenery_sort), [set](size_t i) { set([&](auto& n) { n.scenery_sort = settings::ScenerySort(i); }); })
            .enabled = app.gpu() != nullptr;
        // A mod course's rain, lightning and storm light (the shared engine's race/weather.h), from the next race: as the course
        // asks (Full), fewer raindrops (Reduced), or none of it (Off: no rain, flashes or thunder, the course's own light).
        rows_.choice(tr("Weather effects", "天气特效", "天氣特效", "天候エフェクト"),
                     {gt3r::platform::is_mobile()
                          ? tr("Automatic (Reduced)", "自动（性能）", "自動（效能）", "自動（軽量）")
                          : tr("Automatic (Full)", "自动（完整）", "自動（完整）", "自動（フル）"),
                      tr("Full", "完整", "完整", "フル"),
                      tr("Reduced", "性能（推荐）", "效能（推薦）", "軽量（推奨）"),
                      tr("Off", "关闭", "關閉", "オフ")},
                     size_t(v.weather_effects), [set](size_t i) { set([&](auto& n) { n.weather_effects = settings::WeatherEffects(i); }); })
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

        const std::string detail_auto = app.automatic_value("car_detail", "original");
        const char* detail_auto_label =
            detail_auto == "full" ? tr("Automatic (Full)", "自动（最高）", "自動（最高）", "自動（最高）")
          : detail_auto == "high" ? tr("Automatic (High)", "自动（高）", "自動（高）", "自動（高）")
                                  : tr("Automatic (Original)", "自动（原版）", "自動（原版）", "自動（オリジナル）");
        rows_.choice(tr("Car detail in races", "比赛车辆细节", "比賽車輛細節", "レース車両ディテール"),
                     {detail_auto_label, tr("Original", "原版（推荐）", "原版（推薦）", "オリジナル（推奨）"), tr("High", "高", "高", "高"), tr("Full", "最高", "最高", "最高")},
                     v.car_detail ? size_t(*v.car_detail) + 1 : 0,
                     [set](size_t i) { set([&](auto& n) { n.car_detail = i ? std::optional(settings::CarDetail(i - 1)) : std::nullopt; }); });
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
            // (Automatic: the performance benchmark's for this device, else the default)
            const std::string ls_auto = app.automatic_value("lighting_shading", "original"), rt_auto = app.automatic_value("ray_tracing", "off");
            const char* ls_name = ls_auto == "full" ? tr("Automatic (Full)", "自动（完整）", "自動（完整）", "自動（フル）")
                                : ls_auto == "hdr"  ? tr("Automatic (HDR & bloom)", "自动（HDR 与泛光）", "自動（HDR 與泛光）", "自動（HDR・ブルーム）")
                                                    : tr("Automatic (Original)", "自动（原版）", "自動（原版）", "自動（オリジナル）");
            const char* rt_name = rt_auto == "full"     ? tr("Automatic (Full)", "自动（完整）", "自動（完整）", "自動（フル）")
                                : rt_auto == "standard" ? tr("Automatic (Standard)", "自动（标准）", "自動（標準）", "自動（標準）")
                                : rt_auto == "shadows"  ? tr("Automatic (Shadows only)", "自动（仅阴影）", "自動（僅陰影）", "自動（影のみ）")
                                                        : tr("Automatic (Off)", "自动（关闭）", "自動（關閉）", "自動（オフ）");
            config_row(app, tr("Lighting & shading", "光照与着色", "光照與著色", "ライティング"), "video", "lighting_shading",
                       {{"auto", ls_name},
                        {"original", tr("Original", "原版", "原版", "オリジナル")},
                        {"hdr", tr("HDR & bloom", "HDR 与泛光", "HDR 與泛光", "HDR・ブルーム")},
                        {"full", tr("Full", "完整增强", "完整增強", "フル")}}, "auto");
            PageRow& ls = rows_.rows.back();
            ls.enabled = cinema_ok;
            if (!note.empty()) ls.tag = note;
            const bool full_ls = app.effect_settings().use_full_lighting();
            config_row(app, tr("Ray tracing", "光线追踪", "光線追踪", "レイトレーシング"), "video", "ray_tracing",
                       {{"auto", rt_name},
                        {"off", tr("Off", "关闭", "關閉", "オフ")},
                        {"shadows", tr("Shadows only", "仅阴影", "僅陰影", "影のみ")},
                        {"standard", tr("Standard", "标准", "標準", "標準")},
                        {"full", tr("Full", "完整", "完整", "フル")}}, "auto");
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
        if (app.video().gpu != settings::Gpu::Automatic || app.renderer_needs_restart()) return tr("Automatic", "自动", "自動", "自動");
        if (!app.gpu()) return tr("Automatic (2D pages only)", "自动（仅 2D 页面）", "自動（僅 2D 頁面）", "自動（2Dのみ）");
        return std::string(tr("Automatic (", "自动（", "自動（", "自動（")) + (app.gpu()->gles() ? std::string("OpenGL ES") : driver_name(app)) + tr(")", "）", "）", "）");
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
        std::vector<std::pair<std::string, std::string>> devices{{"", tr("The system's", "系统默认", "系統預設", "システム既定")}};
        for (const std::string& d : gt3r::AudioEngine::playback_devices()) devices.emplace_back(d, d);
        if (std::none_of(devices.begin(), devices.end(), [&](const auto& d) { return d.first == s.device; })) devices.emplace_back(s.device, s.device + tr(" (not connected)", "（未连接）", "（未連線）", "（未接続）"));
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
        rows_.heading(tr("Your music: MP3, FLAC, WAV and Ogg files play as race songs", "自定义音乐：支持 MP3 / FLAC / WAV / Ogg 作为赛中 BGM", "自訂音樂：支援 MP3 / FLAC / WAV / Ogg 作為賽中 BGM", "カスタムBGM：MP3 / FLAC / WAV / Ogg をレース曲として再生"));
        static constexpr audio::SongSource kSources[] = {audio::SongSource::Game, audio::SongSource::Yours, audio::SongSource::Both};
        const size_t source = music.source() == audio::SongSource::Game ? 0 : music.source() == audio::SongSource::Yours ? 1 : 2;
        PageRow& src = rows_.choice(tr("Race songs", "比赛音乐来源", "比賽音樂來源", "レースBGM"),
                                    {tr("The game's music list", "仅游戏原声", "僅遊戲原聲", "ゲーム標準BGM"),
                                     tr("Your songs", "仅自定义音乐", "僅自訂音樂", "カスタム曲のみ"),
                                     tr("Both, mixed", "混合播放", "混合播放", "両方ミックス")}, source, [a, keep](size_t i) {
            a->your_music().set_source(kSources[std::min<size_t>(i, 2)]);
            keep("source", std::string(audio::song_source_name(kSources[std::min<size_t>(i, 2)])).c_str());
        });
        if (source != 0 && !lib.has_songs()) src.tag = tr("the game's until songs are found", "未找到自定义歌曲时使用原声", "未找到自訂歌曲時使用原聲", "曲が見つかるまで標準BGM");
        rows_.choice(tr("Next race starts with", "下场比赛音乐", "下場比賽音樂", "次のレースの曲"),
                     {tr("The next song", "切换下一首", "切換下一首", "次の曲へ"), tr("The same song", "继续当前歌曲", "繼續目前歌曲", "同じ曲を続ける")}, music.same_song(), [a, keep](size_t i) {
            a->your_music().set_same_song(i == 1);
            keep("next_race", i == 1 ? "same" : "next");
        });
        // Phones and tablets: a chosen folder by its name (its path is long), the game's as the Files app shows it.
        const bool mobile = gt3r::platform::is_mobile(), chosen = app.music_folder_chosen();
        std::string shown = app.music_folder();
        while (shown.size() > 1 && (shown.back() == '/' || shown.back() == '\\')) shown.pop_back();
        if (mobile) shown = shown.substr(shown.find_last_of("/\\") + 1);
        PageRow& folder = rows_.action(tr("Music folder", "音乐目录", "音樂目錄", "音楽フォルダ"),
                                       chosen ? shown : mobile ? "GT4 Revisited > music" : tr("music, in the data folder", "数据目录下的 music", "資料目錄下的 music", "データフォルダ内の music"),
                                       tr("choose another", "更换目录", "更換目錄", "変更"), [this, a] { choose_music_folder(*a); });
        if (chosen) folder.other = [a] { a->set_music_folder(""); }, folder.other_hint = tr("the game's music folder", "恢复默认目录", "恢復預設目錄", "標準フォルダに戻す");
        if (!mobile || !chosen) rows_.action(tr("Open the music folder", "打开音乐目录", "開啟音樂目錄", "音楽フォルダを開く"), "", mobile ? tr("in the Files app", "在文件应用中打开", "在檔案應用中開啟", "ファイルアプリで開く") : tr("copy songs in", "打开目录", "開啟目錄", "開く"), [this, a] { show(*a, a->music_folder()); });
        // Android: reading audio files not allowed (refused, or turned off in its settings).
        if (music_refused_ || (chosen && !app.music_access()))
            rows_.action(tr("Allow music access", "允许访问音乐", "允許存取音樂", "音楽アクセスを許可"), "Permissions > Music and audio", tr("open Android's settings", "打开系统设置", "開啟系統設定", "設定を開く"), [this] {
                if (!gt3r::platform::open_app_settings()) say(tr("Android's settings could not be opened", "无法打开系统设置", "無法開啟系統設定", "システム設定を開けませんでした"), true);
            });
        std::string songs = lib.scanning() ? std::string(tr("looking for songs...", "正在扫描歌曲...", "正在掃描歌曲...", "曲を検索中..."))
                          : lib.has_songs() ? tr_count(lib.songs().size(), "song", "songs", "首歌曲", "首歌曲", "曲")
                                            : std::string(tr("none yet", "暂无歌曲", "暫無歌曲", "曲なし"));
        if (!lib.scanning()) {
            if (chosen && !app.music_access()) songs = tr("music access is off", "未授权音乐访问", "未授權音樂存取", "音楽アクセス無効");
            else if (!lib.folder_found() && !app.music_folder().empty() && !lib.has_songs()) songs = tr("folder not found", "目录不存在", "目錄不存在", "フォルダが見つかりません");
            else if (lib.capped()) songs += tr(" (the first ones kept)", "（已达数量上限）", "（已達數量上限）", "（上限到達）");
            // Files in other formats (AAC, Opus...) and damaged ones are skipped: said, as they are missing.
            if (const size_t skipped = lib.unplayable() + lib.broken())
                songs += ", " + tr_count(skipped, "file", "files", "个文件已跳过", "個檔案已略過", "件スキップ");
        }
        rows_.action(tr("Songs", "已扫描曲目", "已掃描曲目", "スキャン済み曲"), songs, tr("look for new songs", "重新扫描", "重新掃描", "再スキャン"), [a] { a->your_music().rescan(); });
        if (lib.has_songs()) {
            const std::string checked = std::to_string(music.playlist().checked_count()) + " / " + std::to_string(lib.songs().size()) + tr(" on the list", " 已勾选", " 已勾選", " 選択中");
            rows_.action(song_list_row_label(), checked, tr("check or uncheck songs", "勾选曲目", "勾選曲目", "曲を編集"), [this] { song_list_ = true, rows_.selected = 0, rows_.scroll.first = 0; });
        }
        rows_.choice(tr("Song on the race's pause", "暂停画面显示曲名", "暫停畫面顯示曲名", "ポーズ画面に曲名表示"),
                     {tr("Not shown", "隐藏", "隱藏", "非表示"), tr("Its title, and {L1} {R1} to skip", "显示曲名并允许 {L1} {R1} 切歌", "顯示曲名並允許 {L1} {R1} 切歌", "曲名表示・{L1} {R1}で曲送り")}, app.show_song(), [keep](size_t i) { keep("show_song", i ? "on" : "off"); });
    }

    // The performance benchmark's results (app/device_test.cpp): what it measured and what each Automatic setting is now.
    static const char* bench_row_label() { return tr("Performance benchmark", "性能基准测试", "效能基準測試", "パフォーマンス測定"); }
    void open_bench_results() { bench_results_ = true, page_ = kDisplay, sections_.focused = false, rows_.selected = 0, rows_.scroll.first = 0; }
    void bench_results(App& app) {
        const App::DeviceTestStatus t = app.device_test_status();
        const gt3r::render::device_test::FileState* f = app.device_test_result();
        page_title_ = bench_row_label();
        if (t.running) rows_.info(tr("Running", "测试运行中", "測試執行中", "測定中"), "");
        else if (t.failed) rows_.info(tr("The benchmark could not finish.", "基准测试未能完成。", "基準測試未能完成。", "測定を完了できませんでした。"), "");
        else if (t.stopped) rows_.info(tr("The benchmark was stopped.", "基准测试已中止。", "基準測試已中止。", "測定が中止されました。"), "");
        rows_.info(tr("Measured with the benchmark's settings, not yours.", "按基准预设自动测量，不改动手动项。", "按基準預設自動測量，不改動手動項。", "ベンチマーク標準設定で測定されます。"), "");
        if (f && !t.running) {
            const gt3r::render::device_test::Result& r = *f->result;
            if (app.device_test_hand_set()) rows_.action(tr("Use the benchmark's settings", "应用基准推荐设置", "套用基準推薦設定", "推奨設定を適用"), "", tr("use", "应用", "套用", "適用"), [&app] { app.use_device_result(); });
            rows_.info(tr("Graphics", "显卡设备", "顯示卡裝置", "グラフィックス"), app.device_test_gpu());
            for (const gt3r::render::device_test::ResultRow& row : gt3r::render::device_test::measured_rows(*f, tr("Ray tracing", "光线追踪", "光線追踪", "レイトレーシング"))) {
                if (row.heading) rows_.heading(row.label);
                else rows_.info(row.label, row.value);
            }
            rows_.heading(tr("Automatic settings", "自动挡推荐结果", "自動檔推薦結果", "自動設定の結果"));
            const auto value = [&](const char* key) {
                for (const auto& [k, v] : r.values)
                    if (k == key) return v;
                return std::string();
            };
            // (a setting chosen by hand keeps its value: shown beside the benchmark's)
            const auto row = [&](const char* label, const char* key, const std::string& shown) {
                PageRow& p = rows_.info(label, shown);
                if (gt3r::render::device_test::set_by_hand(app.config(), key)) p.tag = tr("set by you", "已手动指定", "已手動指定", "手動設定済み");
            };
            const std::string msaa = value("msaa");
            row(tr("Anti-aliasing", "抗锯齿 (MSAA)", "抗鋸齒 (MSAA)", "アンチエイリアス"), "msaa", msaa.empty() || msaa == "1" ? std::string(tr("None", "关闭", "關閉", "なし")) : msaa + "x MSAA");
            const std::string detail = value("car_detail");
            row(tr("Car detail in races", "比赛车辆细节", "比賽車輛細節", "レース車両ディテール"), "car_detail", detail == "full" ? tr("Full", "最高", "最高", "最高") : detail == "high" ? tr("High", "高", "高", "高") : tr("Original", "原版", "原版", "オリジナル"));
            row(tr("Tire smoke quality", "轮胎烟雾画质", "輪胎煙霧畫質", "タイヤ煙品質"), "smoke_picture", value("smoke_picture") == "smaller" ? tr("Reduced", "性能", "效能", "軽量") : tr("Full", "完整", "完整", "高画質"));
            // Lighting and ray tracing: tried where the passes run, when the highest settings hold 60 fps.
            const std::string lighting = value("lighting_shading"), rt = value("ray_tracing");
            if (lighting.empty()) {
                rows_.info(tr("Lighting & shading", "光照与着色", "光照與著色", "ライティング"), tr("Original", "原版", "原版", "オリジナル")).tag = tr("ray tracing needs Vulkan or Metal", "光追需要 Vulkan 或 Metal", "光追需要 Vulkan 或 Metal", "Vulkan/Metalが必要");
                rows_.info(tr("Ray tracing", "光线追踪", "光線追踪", "レイトレーシング"), tr("Not tried", "未测试", "未測試", "未測定"));
            } else {
                row(tr("Lighting & shading", "光照与着色", "光照與著色", "ライティング"), "lighting_shading", lighting == "full" ? tr("Full", "完整", "完整", "フル") : lighting == "hdr" ? tr("HDR & bloom", "HDR 与泛光", "HDR 與泛光", "HDR・ブルーム") : tr("Original", "原版", "原版", "オリジナル"));
                row(tr("Ray tracing", "光线追踪", "光線追踪", "レイトレーシング"), "ray_tracing", rt == "full" ? tr("Full", "完整", "完整", "フル") : rt == "standard" ? tr("Standard", "标准", "標準", "標準") : rt == "shadows" ? tr("Shadows only", "仅阴影", "僅陰影", "影のみ") : tr("Off", "关闭", "關閉", "オフ"));
                PageRow& p = rows_.rows.back();
                if (p.tag.empty()) p.tag = r.trials.empty() ? tr("tried at 60 fps only", "仅在 60fps 下测试", "僅在 60fps 下測試", "60fps時のみ測定") : r.trial < 0 ? tr("no tier held 60 fps", "无档位稳 60fps", "無檔位穩 60fps", "60fps維持不可") : "";
            }
            // (the 3D resolution is dynamic resolution's to move; the benchmark only lets it go lower)
            row(tr("3D resolution", "3D 渲染分辨率", "3D 渲染解析度", "3D解像度"), "render_scale", tr("Automatic", "自动", "自動", "自動"));
            if (app.video().dynamic_resolution)
                rows_.info(tr("Dynamic resolution's lowest", "动态分辨率下限", "動態解析度下限", "動的解像度の下限"), settings::percent(r.low_floor ? gt3r::platform::kMinRenderScale : gt3r::render::DynamicScale::kMin));
        }
        rows_.action(tr("Run again", "重新测试", "重新測試", "再測定"), "", tr("run", "运行", "執行", "実行"), [&app] { app.start_device_test(); }).enabled = app.gpu() != nullptr && app.disc() && !t.running;
    }

    static const char* song_list_row_label() { return tr("Your songs' list", "自定义歌单", "自訂歌單", "カスタム曲リスト"); }
    void song_list(App& app) {
        App* a = &app;
        audio::YourMusic& music = app.your_music();
        page_title_ = tr("Your songs", "自定义歌曲", "自訂歌曲", "カスタム曲");
        rows_.heading(tr("Your songs: checked songs play (in the game's list's order, or shuffled as it is)", "已勾选的歌曲将在比赛中播放", "已勾選的歌曲將在比賽中播放", "選択した曲がレース中に再生されます"));
        for (const gt3r::race::CustomSong& song : music.library().songs()) {
            const bool on = music.playlist().checked(song.id);
            std::string label = song.title.empty() ? song.rel : song.title;
            if (!song.artist.empty()) label += " / " + song.artist;
            PageRow& r = rows_.action(Ui::elide(label, 420),
                                      on ? tr("on the list", "已启用", "已啟用", "オン") : tr("off", "已禁用", "已停用", "オフ"),
                                      on ? tr("take it off", "取消勾选", "取消勾選", "外す") : tr("put it on", "勾选", "勾選", "選ぶ"),
                                      [a, id = song.id, on] { a->your_music().set_checked(id, !on); });
            r.bad = !on;
        }
    }

    void choose_music_folder(App& app) {
        if (music_picking_ || save_picking_) return;
        if (app.scripted()) { // (a scripted run's answer: GT4R_DIALOG)
            if (const char* path = SDL_getenv("GT4R_DIALOG")) app.set_music_folder(path);
            return;
        }
        if (!gt3r::platform::start_folder_pick(app.window(), app.music_folder(), gt3r::platform::FolderUse::Music))
            return say(tr("A folder picker could not be shown", "无法打开文件夹选择器", "無法開啟資料夾選擇器", "フォルダ選択を開けませんでした"), true);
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
        case Kind::NoAccess: say(tr("Music access was not allowed: Allow music access opens Android's settings", "未授予音乐访问权限：点击“允许访问音乐”可打开系统设置", "未授予音樂存取權限：點擊「允許存取音樂」可開啟系統設定", "音楽アクセスが未許可です：設定画面から許可してください"), true); break;
        case Kind::Elsewhere: say(tr("Choose a folder on this device or its memory card (not in a cloud drive)", "请选择本机或存储卡上的文件夹（不支持云盘）", "請選擇本機或記憶卡上的資料夾（不支援雲端硬碟）", "端末またはメモリカード内のフォルダを選択してください（クラウド不可）"), true); break;
        default: say(tr("A folder picker could not be shown", "无法打开文件夹选择器", "無法開啟資料夾選擇器", "フォルダ選択を開けませんでした"), true); break;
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
            rows_.choice(tr("Another window in front", "窗口失焦行为", "視窗失焦行為", "非アクティブ時"),
                         {tr("The race pauses", "暂停比赛", "暫停比賽", "レースを一時停止"), tr("Controllers keep driving", "手柄继续响应", "手把繼續響應", "操作を継続")}, in.background(), [&in, keep](size_t i) { in.set_background(i == 1), keep(); });
#ifdef SDL_PLATFORM_WINDOWS
        PageRow& xbox = rows_.choice(tr("Xbox controllers", "Xbox 手柄驱动", "Xbox 手把驅動", "Xboxコントローラー"),
                                     {"XInput", tr("Raw Input, with the triggers' motors", "Raw Input（支持扳机震动）", "Raw Input（支援扳機震動）", "Raw Input（トリガー振動対応）")}, in.xbox_rawinput(), [&in, keep](size_t i) { in.set_xbox_rawinput(i == 1), keep(); });
        if (const char* started = SDL_GetHint(SDL_HINT_JOYSTICK_RAWINPUT); started && in.xbox_rawinput() != (*started == '1')) xbox.tag = tr("after a restart", "重启后生效", "重啟後生效", "再起動後に適用");
#endif
        rows_.heading(tr("Connected", "已连接设备", "已連線裝置", "接続中のデバイス"));
        const std::vector<std::string> names = in.device_names();
        for (const std::string& n : names) rows_.info(n, "");
        if (names.empty()) rows_.info(app.touch_ui() ? tr("Only the touch screen", "仅触控屏", "僅觸控螢幕", "タッチスクリーンのみ") : tr("Only the keyboard", "仅键盘", "僅鍵盤", "キーボードのみ"), "");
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
        rows_.heading(tr("Touch screen", "触控屏幕", "觸控螢幕", "タッチ操作"));
        rows_.action(tr("Layout", "按键布局编辑", "按鍵佈局編輯", "レイアウト編集"), "", tr("place, size and hide the controls", "调整位置与大小", "調整位置與大小", "配置を編集"), [a] { a->push(make_touch_editor_screen()); });
        rows_.choice(tr("On-screen controls", "虚拟按键显示", "虛擬按鍵顯示", "画面コントローラー"),
                     {tr("Shown after a touch", "触屏后显示", "觸控後顯示", "タッチ時のみ表示"), tr("Always shown", "始终显示", "始終顯示", "常に表示"), tr("Never shown", "始终隐藏", "始終隱藏", "非表示")}, size_t(c.mode), [set](size_t i) { set([&](TC& n) { n.mode = TC::Mode(i); }); });
        rows_.choice(tr("Steering", "转向方式", "轉向方式", "ステアリング方式"),
                     {tr("Drag on the left half", "左侧滑动", "左側滑動", "左半分ドラッグ"), tr("Tilt the device", "重力感应", "重力感應", "本体傾き"), tr("Left and right buttons", "左右方向键", "左右方向鍵", "左右ボタン")}, size_t(c.steering),
                     [set](size_t i) { set([&](TC& n) { n.steering = TC::Steering(i); }); });
        rows_.choice(tr("Pedals", "油门/刹车方式", "油門/煞車方式", "ペダル方式"),
                     {tr("Higher on the pedal, harder", "按压高度线性", "按壓高度線性", "タッチ位置で調整"), tr("As hard as the screen is pressed", "按压力度线性", "按壓力度線性", "圧力で調整"), tr("Always all the way", "始终全开", "始終全開", "常にフル")}, size_t(c.pedals),
                     [set](size_t i) { set([&](TC& n) { n.pedals = TC::Pedals(i); }); });
        rows_.slider(tr("Pedal minimum", "踏板最小输出", "踏板最小輸出", "ペダル最小値"), c.pedal_min, 0.0f, 1.0f, 0.05f, percent,
                     [set](float v) { set([&](TC& n) { n.pedal_min = v; }); });
        rows_.slider(tr("Steering drag for full lock", "满舵滑动距离", "滿舵滑動距離", "最大操舵ドラッグ幅"), c.steer_range, 0.03f, 0.5f, 0.01f, [percent](float v) { return percent(v) + tr(" of the screen", " 屏宽", " 屏寬", " 画面幅"); },
                     [set](float v) { set([&](TC& n) { n.steer_range = v; }); });
        rows_.slider(tr("Tilt for full lock", "满舵倾斜角度", "滿舵傾斜角度", "最大操舵傾き角"), c.tilt_range, 10, 90, 1, [](float v) { return std::to_string(int(std::lround(v))) + tr(" degrees", " 度", " 度", "度"); },
                     [set](float v) { set([&](TC& n) { n.tilt_range = v; }); });
        rows_.choice(tr("Look around", "划屏环视", "劃屏環視", "視点移動"), {tr("Off", "关闭", "關閉", "オフ"), tr("Drag sideways on the open screen", "空白处横向滑动", "空白處橫向滑動", "空き領域ドラッグ")}, c.look, [set](size_t i) { set([&](TC& n) { n.look = i == 1; }); });
        rows_.slider(tr("Controls' opacity", "按键透明度", "按鍵透明度", "不透明度"), c.opacity, 0.05f, 1, 0.05f, percent, [set](float v) { set([&](TC& n) { n.opacity = v; }); });
        rows_.slider(tr("Controls' size", "按键大小", "按鍵大小", "ボタンサイズ"), c.size, 0.6f, 1.6f, 0.05f, percent, [set](float v) { set([&](TC& n) { n.size = v; }); });
        rows_.choice(tr("Pedals on the", "左右手布局", "左右手佈局", "ペダル位置"),
                     {tr("Right, steering on the left", "右油门 / 左转向", "右油門 / 左轉向", "右ペダル・左操舵"), tr("Left, steering on the right", "左油门 / 右转向", "左油門 / 右轉向", "左ペダル・右操舵")}, c.left_handed,
                     [set](size_t i) { set([&](TC& n) { n.left_handed = i == 1; }); });
        if (gt3r::InputManager::phone_vibration_available()) {
            gt3r::InputManager& in = app.input();
            rows_.choice(tr("Phone vibration", "机身马达震动", "機身馬達震動", "本体バイブ"), {tr("Off", "关闭", "關閉", "オフ"), tr("When the controls have no motor", "手柄无马达时启用", "手把無馬達時啟用", "モーターなし時のみ")}, in.phone_vibration(), [a, &in](size_t i) {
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
        rows_.heading(tr("Your cameras", "自定义镜头", "自訂鏡頭", "カスタムカメラ"));
        for (const gt3r::race::CustomCamera& c : cams) {
            const int id = c.id;
            if (select_camera_ == id) rows_.selected = int(rows_.rows.size()), select_camera_ = 0;
            rows_.action(c.name, c.enabled ? tr("Enabled", "已启用", "已啟用", "有効") : tr("Disabled", "已禁用", "已停用", "無効"), tr("open", "打开", "開啟", "開く"), [this, id] {
                camera_page_ = id, message_.clear(), rows_.selected = 0, rows_.scroll.first = 0;
            });
        }
        const bool disc = app.db() != nullptr, room = int(cams.size()) < gt3r::race::CustomCamera::kMaxCameras;
        PageRow& add = rows_.action(tr("New camera", "新建自定义镜头", "建立自訂鏡頭", "新規カメラ"),
                                    !disc ? tr("needs a disc", "需要已加载光盘", "需要已載入光碟", "ディスクが必要")
                                  : room  ? tr("placed round your car in a moment of a race", "在赛场实景中自由摆放镜头", "在賽場實景中自由擺放鏡頭", "レース画面でカメラを配置")
                                          : tr("as many as there can be", "已达数量上限", "已達數量上限", "上限に達しました"),
                                    tr("place it", "配置", "配置", "配置"), [this, a, cams] {
            gt3r::race::CustomCamera c;
            c.id = gt3r::race::new_custom_camera_id(cams);
            c.name = gt3r::race::new_custom_camera_name(cams);
            new_camera_ = c.id; // (its page once saved)
            a->push(make_camera_editor_screen(*a, std::move(c), true));
        });
        add.enabled = disc && room;
        PageRow& in = rows_.action(tr("Import cameras", "导入镜头配置", "匯入鏡頭設定", "カメラをインポート"),
                                   room ? tr("a camera file's, added after yours", "从 .ini 文件导入", "從 .ini 檔案匯入", ".iniファイルから読込") : tr("as many as there can be", "已达数量上限", "已達數量上限", "上限に達しました"),
                                   tr("choose the file", "选择文件", "選擇檔案", "選択"), [this, a] {
            camera_import_ = true;
            camera_file_.open_file(*a, kCameraFilters, int(SDL_arraysize(kCameraFilters)));
        });
        in.enabled = room && !camera_file_.waiting();
        PageRow& out = rows_.action(tr("Export all cameras", "导出全部镜头", "匯出全部鏡頭", "全カメラをエクスポート"),
                                    tr("into a file, to keep or to share", "保存为 .ini 文件备份或分享", "儲存為 .ini 檔案備份或分享", ".iniファイルに書き出し"),
                                    tr("choose the place", "导出", "匯出", "保存先を選択"), [this, a, cams] { export_cameras(*a, cams, "GT4R cameras.ini"); });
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
        rows_.action(tr("Name", "镜头名称", "鏡頭名稱", "カメラ名"), c.name, tr("type a new one", "重命名", "重新命名", "名前変更"), [this, a, c] {
            naming_id_ = c.id;
            name_field_.open(*a, tr("Camera name", "镜头名称", "鏡頭名稱", "カメラ名"), tr("OK", "确定", "確定", "決定"), c.name);
        });
        rows_.choice(tr("Status", "启用状态", "啟用狀態", "状態"), {tr("Disabled", "已禁用", "已停用", "無効"), tr("Enabled", "已启用", "已啟用", "有効")}, c.enabled ? 1 : 0, [cams, i, store](size_t v) {
            std::vector<gt3r::race::CustomCamera> n = cams;
            n[i].enabled = v == 1;
            store(n);
        });
        PageRow& edit = rows_.action(tr("Edit the view", "编辑视角位置", "編輯視角位置", "視点を編集"),
                                     app.db() ? tr("round your car in a moment of a race", "在实景中微调位置与角度", "在實景中微調位置與角度", "レース画面で位置調整") : tr("needs a disc", "需要已加载光盘", "需要已載入光碟", "ディスクが必要"),
                                     tr("place it", "编辑", "編輯", "編集"), [a, c] { a->push(make_camera_editor_screen(*a, c, false)); });
        edit.enabled = app.db() != nullptr;
        rows_.info(tr("Order", "切换顺序", "切換順序", "順番"), std::to_string(i + 1) + " / " + std::to_string(cams.size()) + tr(", after the built-in views", "（排在内置视角之后）", "（排在內建視角之後）", "（標準視点の後）"));
        PageRow& up = rows_.action(tr("Move earlier", "前移一位", "前移一位", "前へ移動"), tr("the camera button comes to it sooner", "切换视角时更早出现", "切換視角時更早出現", "視点切替順を早める"), tr("move it", "前移", "前移", "移動"), [cams, i, store] {
            std::vector<gt3r::race::CustomCamera> n = cams;
            std::swap(n[i], n[i - 1]);
            store(n);
        });
        up.enabled = i > 0;
        PageRow& down = rows_.action(tr("Move later", "后移一位", "後移一位", "後へ移動"), tr("the camera button comes to it later", "切换视角时更晚出现", "切換視角時更晚出現", "視点切替順を遅らせる"), tr("move it", "后移", "後移", "移動"), [cams, i, store] {
            std::vector<gt3r::race::CustomCamera> n = cams;
            std::swap(n[i], n[i + 1]);
            store(n);
        });
        down.enabled = i + 1 < cams.size();
        PageRow& copy = rows_.action(tr("Duplicate", "复制此镜头", "複製此鏡頭", "複製"), tr("a copy after it, to make a variation", "创建副本以作微调", "建立副本以作微調", "コピーを作成"), tr("copy it", "复制", "複製", "複製"), [this, cams, i, store] {
            std::vector<gt3r::race::CustomCamera> n = cams;
            gt3r::race::CustomCamera k = n[i];
            k.id = gt3r::race::new_custom_camera_id(n);
            k.name = (k.name + " copy").substr(0, gt3r::race::CustomCamera::kMaxName);
            n.insert(n.begin() + std::ptrdiff_t(i) + 1, k);
            store(n);
            camera_page_ = k.id, rows_.selected = 0;
        });
        copy.enabled = int(cams.size()) < gt3r::race::CustomCamera::kMaxCameras;
        PageRow& out = rows_.action(tr("Export this camera", "导出此镜头", "匯出此鏡頭", "このカメラを書き出し"), tr("into a file, to keep or to share", "保存为 .ini 文件", "儲存為 .ini 檔案", ".iniファイルに保存"), tr("choose the place", "导出", "匯出", "保存"), [this, a, c] { export_cameras(*a, {c}, gt3r::race::camera_file_name(c.name)); });
        out.enabled = !camera_file_.waiting();
        rows_.action(tr("Delete", "删除镜头", "刪除鏡頭", "削除"), "", tr("delete it", "删除", "刪除", "削除"), [this, cams, i, store] {
            question_.ask(tr("Delete the camera?", "确定删除此镜头？", "確定刪除此鏡頭？", "このカメラを削除しますか？"),
                          {"\"" + cams[i].name + "\"" + tr(" is removed.", " 将被永久删除。", " 將被永久刪除。", " を削除します。")},
                          tr("Delete", "删除", "刪除", "削除"), tr("Keep", "保留", "保留", "キャンセル"), [this, cams, i, store] {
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
            say(ok ? std::string(tr("Exported ", "已导出 ", "已匯出 ", "エクスポート完了：")) + tr_count(camera_export_.size(), "camera", "cameras", "个视角", "個視角", "件のカメラ") + tr(" to ", " 到 ", " 到 ", " → ") + file
                   : std::string(tr("Could not save ", "无法保存 ", "無法儲存 ", "保存失敗：")) + file, !ok);
            return;
        }
        const std::optional<Bytes> b = gt3r::read_host_file(path);
        const std::vector<gt3r::race::CustomCamera> in = b ? gt3r::race::import_custom_cameras(std::string_view(reinterpret_cast<const char*>(b->data()), b->size())) : std::vector<gt3r::race::CustomCamera>{};
        if (in.empty()) return say(b ? std::string(tr("No cameras in ", "未找到视角配置：", "未找到視角設定：", "カメラ設定なし：")) + file : std::string(tr("Could not read ", "无法读取 ", "無法讀取 ", "読込失敗：")) + file, true);
        std::vector<gt3r::race::CustomCamera> cams = gt3r::race::load_custom_cameras(app.config());
        const int added = gt3r::race::add_custom_cameras(cams, in);
        gt3r::race::save_custom_cameras(app.config(), cams);
        app.save_config();
        std::string said = std::string(tr("Imported ", "已导入 ", "已匯入 ", "インポート完了：")) + tr_count(size_t(added), "camera", "cameras", "个视角", "個視角", "件のカメラ") + tr(" from ", " 来自 ", " 來自 ", " ← ") + file;
        if (size_t(added) < in.size()) said += " (" + std::to_string(gt3r::race::CustomCamera::kMaxCameras) + tr(" cameras at most)", " 个视角上限)", " 個視角上限)", " 件が上限)");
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
                if (gt3r::is_unmounted_optional_dlc_path(p)) return;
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
            rows_.info(tr("Disc", "当前光盘", "目前光碟", "現在のディスク"), d.description + (d.serial.empty() ? std::string() : ", " + gt3r::short_serial(d.serial) + " v" + d.version));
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
            if (d.mod == DiscMod::SpecII) {
                rows_.info(tr("Spec II was created by TheAdmiester and the Spec II Mod contributors.",
                              "Spec II 原版 Mod 由 TheAdmiester 及 Spec II Mod 贡献者创作。",
                              "Spec II 原版 Mod 由 TheAdmiester 及 Spec II Mod 貢獻者創作。",
                              "Spec II は TheAdmiester 氏と Spec II Mod 貢献者によって制作されました。"),
                           "");
                rows_.info(tr("Spec II in GT4 Revisited is an independent implementation of the game, not an emulator.",
                              "GT4 Revisited 中的 Spec II 为独立引擎原生实现，并非模拟器。",
                              "GT4 Revisited 中的 Spec II 為獨立引擎原生實作，並非模擬器。",
                              "GT4 Revisited の Spec II はエミュレータではなく独自のネイティブ実装です。"),
                           "");
                rows_.info(tr("Please report bugs to matt-pulsipher/GT4-Revisited on GitHub.",
                              "如有问题请前往 GitHub 的 matt-pulsipher/GT4-Revisited 反馈。",
                              "如有問題請前往 GitHub 的 matt-pulsipher/GT4-Revisited 回報。",
                              "不具合は GitHub の matt-pulsipher/GT4-Revisited へ報告してください。"),
                           "");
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
            const bool from_dlc3 = k.path.rfind("dlc3:/", 0) == 0;
            const bool from_dlc4 = k.path.rfind("dlc4:/", 0) == 0;
            const bool builtin = k.path.rfind("romfs:/", 0) == 0 || from_dlc3 || from_dlc4;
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
            } else if (from_dlc3) {
                label = tr("Tourist Trophy (Optional DLC3)", "摩托浪漫旅（繁中版 · 可选 DLC3）", "摩托浪漫旅（繁中版 · 可選 DLC3）", "ツーリスト・トロフィー（DLC3）");
                what = tr("Optional DLC3 · uninstallable anytime", "可选扩展 DLC3 · 随时可独立卸载", "可選擴充 DLC3 · 隨時可獨立移除", "任意拡張 DLC3 · いつでも削除可能");
            } else if (from_dlc4) {
                label = tr("Gran Turismo 3: A-Spec (Optional DLC4)", "GT赛车3 A-Spec（可选 DLC4）", "GT賽車3 A-Spec（可選 DLC4）", "グランツーリスモ3 A-Spec（DLC4）");
                what = tr("Optional DLC4 · uninstallable anytime", "可选扩展 DLC4 · 随时可独立卸载", "可選擴充 DLC4 · 隨時可獨立移除", "任意拡張 DLC4 · いつでも削除可能");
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
                r.other = [this, a, path = k.path] { a->forget_disc(path), discs_known_ = false; }, r.other_hint = tr("Forget disc", "移出列表", "移出列表", "一覧から削除");
        }
        save_rows(app);
        rows_.action(tr("Saved games", "存档列表", "存檔列表", "セーブ一覧"), "", tr("manage saves", "管理存档", "管理存檔", "セーブ管理"), [a] { a->push(make_saves_screen(*a)); });
        updates_rows(app);
        rows_.heading(tr("RetroAchievements", "复古成就 (RA)", "復古成就 (RA)", "RetroAchievements"));
        rows_.action(tr("Casual Mode", "休闲模式", "休閒模式", "カジュアルモード"), a->achievements.signed_in() ? a->achievements.account() : std::string(tr("Sign in", "登录账号", "登入帳號", "サインイン")),
                     tr("view achievements", "查看成就", "檢視成就", "実績を見る"), [a] { a->push(make_achievements_screen()); });
        // The server online battles meet through (the offered one until another or none is chosen; the lobby's first page takes a
        // name typed).
        rows_.heading(tr("Online battle", "联机对战", "連線對戰", "オンライン対戦"));
        {
            const std::string now = online_server(app.config());
            std::vector<std::pair<std::string, std::string>> servers{{"", tr("none", "无", "無", "なし")}, {kOfferedServer, kOfferedServer}};
            if (!now.empty() && now != kOfferedServer) servers.emplace_back(now, now);
            rows_.pick(tr("Internet server", "联机服务器", "連線伺服器", "インターネットサーバー"), servers, now, [a](const std::string& v) {
                a->config().set("online", "server", v);
                a->save_config();
            });
        }
        // The liveries other players' cars wear (online_liveries.cpp): downloaded, asked about first, or their cars in the livery's paint.
        {
            const std::string v = online_livery_setting(app.config());
            rows_.choice(tr("Other players' liveries", "其他玩家涂装", "其他玩家塗裝", "他プレイヤーのリバリー"),
                         {tr("Download", "自动下载", "自動下載", "ダウンロード"),
                          tr("Ask first", "下载前询问", "下載前詢問", "毎回確認"),
                          tr("Off", "关闭", "關閉", "オフ")},
                         v == "show" ? 0 : v == "off" ? 2 : 1, [a](size_t i) {
                             a->config().set("online", "liveries", i == 0 ? "show" : i == 2 ? "off" : "ask");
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
        rows_.info(tr("Settings file", "配置文件", "設定檔", "設定ファイル"), app.config_path());
        about_rows();
    }

    // Where the game comes from (the engine's base/build_info.h). A fork's build names its own repository, then the project's.
    void about_rows() {
        const gt3r::SourceInfo& src = gt3r::build_info().source;
        rows_.heading(tr("About", "关于", "關於", "このアプリについて"));
        rows_.info(tr("Version", "版本信息", "版本資訊", "バージョン"), "GT4 Revisited " GT4R_VERSION ", engine " GT3R_VERSION);
        rows_.info(tr("Made by", "制作与维护", "製作與維護", "制作"), src.made_by());
        auto page = [this](const char* label, const std::string& address) {
            rows_.action(label, address, tr("open the page", "打开网页", "開啟網頁", "ページを開く"), [url = "https://" + address] { open_web_page(url); });
        };
        if (src.fork()) page(tr("This version", "当前移植仓库", "目前移植倉庫", "このバージョン"), src.repository);
        page(src.fork() ? tr("Based on", "基于上游项目", "基於上游專案", "ベースプロジェクト")
                        : tr("Project page", "项目主页", "專案主頁", "プロジェクトページ"),
             src.upstream);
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
        if (!launcher) {
            const std::string version = due ? "v" + gt3r::net::prompt_version(up.latest(), up.min_online()).number()
                                            : up.latest().known() ? std::string(tr("up to date", "已是最新", "已是最新", "最新です")) : std::string(tr("no release known", "暂无更新信息", "暫無更新資訊", "情報なし"));
            rows_.action(tr("Download update", "下载更新", "下載更新", "更新をダウンロード"), version,
                         tr("open the update", "打开更新", "開啟更新", "開く"), [] { updates().open_dialog(); }).enabled = due;
        }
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
        rows_.heading(tr("Saves", "存档目录", "存檔目錄", "セーブデータ"));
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
            if (picked && shown.empty()) shown = tr("the folder chosen", "已选目录", "已選目錄", "選択済みフォルダ");
#endif
            // Phones and tablets: a chosen folder by its name (its path is long), the game's as the Files app shows it.
            if (mobile && !picked) shown = shown.substr(shown.find_last_of("/\\") + 1);
            if (!chosen) shown = mobile ? "GT4 Revisited" : tr("the data folder", "默认数据目录", "預設資料目錄", "標準データフォルダ");
            saves_view_.shown = std::move(shown);
        }
        PageRow& saves = rows_.action(tr("Save folder", "存档位置", "存檔位置", "セーブフォルダ"), saves_view_.shown, tr("choose another", "更换目录", "更換目錄", "変更"), [this, a] { choose_save_folder(*a); });
        if (chosen) saves.other = [this, a] { use_save_folder(*a, ""); }, saves.other_hint = tr("the data folder", "恢复默认", "恢復預設", "標準に戻す");
        if (chosen && !saves_view_.reachable) {
            rows_.info(tr("The folder can't be reached", "无法访问该目录", "無法存取該目錄", "フォルダにアクセスできません"), "").bad = true;
            for (const std::string& line : Ui::wrap(tr("It is gone, its drive or memory card is out, or the game no longer has access to it. Choose it again, or go back to the data folder.",
                                                       "目录可能已移动、存储卡已拔出或失去权限，请重新选择或恢复默认目录。",
                                                       "目錄可能已移動、記憶卡已拔出或失去權限，請重新選擇或恢復預設目錄。",
                                                       "フォルダが見つからないかアクセス権がありません。選び直すか標準に戻してください。"), 560))
                rows_.info(line, "");
        }
        if (!picked && (!mobile || !chosen)) rows_.action(tr("Open the save folder", "打开存档目录", "開啟存檔目錄", "セーブフォルダを開く"), "", mobile ? tr("in the Files app", "在文件应用中打开", "在檔案應用中開啟", "ファイルアプリで開く") : tr("open it", "打开", "開啟", "開く"), [this, a] { show(*a, a->save_dir()); });
    }

    void choose_save_folder(App& app) {
        if (save_picking_ || music_picking_ || pack_picking_) return;
        if (app.scripted()) { // (a scripted run's answer: GT4R_DIALOG)
            if (const char* path = SDL_getenv("GT4R_DIALOG")) use_save_folder(app, path);
            return;
        }
        if (!gt3r::platform::start_folder_pick(app.window(), app.save_dir_chosen() ? app.save_dir() : std::string(), gt3r::platform::FolderUse::Saves))
            return say(tr("A folder picker could not be shown", "无法打开文件夹选择器", "無法開啟資料夾選擇器", "フォルダ選択を開けませんでした"), true);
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
        case Kind::NotKept: say(tr("That folder's app doesn't let the game keep using it: choose another", "该目录无法保持访问权限，请换一个目录", "該目錄無法保持存取權限，請換一個目錄", "このフォルダは継続アクセス不可です。別の場所を選択してください"), true); break;
        default: say(tr("A folder picker could not be shown", "无法打开文件夹选择器", "無法開啟資料夾選擇器", "フォルダ選択を開けませんでした"), true); break;
        }
    }

    void use_save_folder(App& app, const std::string& path) {
        bool its_own = false;
        const std::string why = app.set_save_dir(path, &its_own);
        if (!why.empty()) return say(why, true);
        saves_view_.folder.clear(); // (shown again)
        std::string where = app.save_dir_chosen() ? app.save_dir() : std::string(tr("the data folder", "默认数据目录", "預設資料目錄", "データフォルダ"));
        if (gt3r::platform::is_document_tree_path(where)) where = tr("the folder chosen", "所选目录", "所選目錄", "選択したフォルダ");
        say(std::string(its_own ? tr("The games already there are used: ", "已切换至该目录已有存档：", "已切換至該目錄已有存檔：", "既存のセーブを使用：")
                                : tr("Games, replays and photos are kept there now: ", "存档、回放与照片将保存在：", "存檔、重播與照片將儲存在：", "セーブ・リプレイ・写真の保存先：")) + where);
    }

    void show(App& app, const std::string& path) {
        if (app.scripted()) return say(std::string(tr("(not opened in a scripted run) ", "（脚本模式未打开）", "（腳本模式未開啟）", "（スクリプト実行中は開きません）")) + path);
        if (!gt3r::platform::open_user_folder(path, app.data_dir())) say(std::string(tr("It could not be opened: ", "无法打开目录：", "無法開啟目錄：", "開けませんでした：")) + path, true);
    }

    void copy_logs(const std::string& now, const std::string& before) {
        std::string text;
        for (const std::string& p : {before, now})
            if (const auto b = gt3r::read_host_file(p)) text += "--- " + fs::path(p).filename().string() + "\n" + std::string(b->begin(), b->end()) + "\n";
        // (the clipboard of a scripted run is left alone)
        if (scripted_ || SDL_SetClipboardText(text.c_str())) say(std::string(tr("Copied (", "已复制 (", "已複製 (", "コピーしました (")) + std::to_string(text.size() / 1024 + 1) + " KB).");
        else say(std::string(tr("Not copied: ", "复制失败：", "複製失敗：", "コピー失敗：")) + SDL_GetError(), true);
    }

    // --- Mods ---

    size_t campaign_count(const std::string& mod) const {
        return size_t(std::count_if(campaigns_.begin(), campaigns_.end(), [&](const auto& c) { return c.mod == mod; }));
    }

    bool standalone_overlay(const gt3r::ModInfo& m) const {
        // GT Mode discovers campaigns separately from the shared mod catalog.
        return gt3r::overlay::standalone(m) && campaign_count(m.id) == 0;
    }

    std::string contents(const gt3r::ModInfo& m) const {
        std::string out = m.overlay ? gt3r::overlay::menu_labels(*m.overlay).section : "";
        const auto add = [&out](const std::string& s) { out += (out.empty() ? "" : ", ") + s; };
        if (!m.files.empty()) add(tr_count(m.files.size(), "file", "files", "个文件", "個檔案", "ファイル"));
        if (!m.makers.empty()) add(tr_count(m.makers.size(), "manufacturer", "manufacturers", "个厂商", "個廠商", "メーカー"));
        if (!m.cars.empty()) add(tr_count(m.cars.size(), "car", "cars", "辆车", "輛車", "車種"));
        if (!m.courses.empty()) add(tr_count(m.courses.size(), "course", "courses", "条赛道", "條賽道", "コース"));
        if (const auto n = campaign_count(m.id)) add(tr_count(n, "campaign", "campaigns", "个生涯", "個生涯", "キャンペーン"));
        if (!m.events.empty()) add(tr_count(m.events.size(), "event", "events", "个赛事", "個賽事", "イベント"));
        if (!m.liveries.empty()) add(tr_count(m.liveries.size(), "livery", "liveries", "套涂装", "套塗裝", "リバリー"));
        if (!m.wheels.empty()) add(tr_count(m.wheels.size(), "wheel", "wheels", "款轮毂", "款輪圈", "ホイール"));
        if (m.texture_count() != 0) add(tr_count(m.texture_count(), "texture", "textures", "张贴图", "張貼圖", "テクスチャ"));
        if (!m.shaders.empty()) add(tr_count(m.shaders.size(), "shader pass", "shader passes", "个着色器", "個著色器", "シェーダー"));
        return out.empty() ? std::string(tr("No supported files found", "无可用内容", "無可用內容", "対象データなし")) : out;
    }

    void open_mod(const std::string& id) {
        if (mod_ == id) return;
        mod_ = id;
        message_.clear();
        list_row_ = rows_.selected;
        list_first_ = rows_.scroll.first;
        rows_.selected = rows_.scroll.first = 0;
    }

    void enable_mod(App& app, const std::string& id, bool on) {
        app.set_mod_enabled(id, on);
        if (on) check_installed_.insert(id);
    }

    // Queue the same warnings for changes made in the shared editor or browser.
    // The next Mods page rebuild shows them after the shared screen closes.
    gt3r::ModSettingsEditor::Host mod_callbacks(App& app) {
        auto host = gt3r::ModSettingsEditor::callbacks(app);
        host.set_enabled = [this, &app](const std::string& id, bool on) { enable_mod(app, id, on); };
        host.rescan = [this, &app](auto* mods) {
            for (const auto& m : *mods) {
                if (!m.active() || m.cars.empty()) continue;
                const auto* old = find(app, m.id);
                if (!old || old->version != m.version || old->cars != m.cars) check_installed_.insert(m.id);
            }
            app.rescan_mods(mods);
        };
        return host;
    }

    // One dialog for an install or enable, even for a pack of many cars. Mods copied into
    // the folder get the same warning on the list without interrupting a rescan.
    void check_mod_formats(App& app) {
        format_warnings_.clear();
        const auto& mods = app.vfs()->mods();
        if (std::any_of(mods.begin(), mods.end(), [](const auto& m) { return m.active() && !m.cars.empty(); })) {
            if (db::SpecDb* sdb = app.db(); sdb && !sdb->prologue()) {
                const auto& cars = sdb->mod_cars();
                for (const auto& status : cars.statuses()) {
                    if (!status.loaded()) continue;
                    const auto* car = cars.def(status.label);
                    if (car && !car->skipped_settings.empty())
                        format_warnings_[status.mod].insert(car->skipped_settings.begin(), car->skipped_settings.end());
                }
            }
        }
        std::vector<std::string> lines;
        std::string first;
        for (const auto& m : mods) {
            const auto it = format_warnings_.find(m.id);
            if (it == format_warnings_.end() || !check_installed_.count(m.id)) continue;
            if (first.empty()) first = m.id;
            lines.push_back(m.name);
            lines.insert(lines.end(), it->second.begin(), it->second.end());
        }
        check_installed_.clear();
        if (!lines.empty())
            question_.ask("Mod warning", lines, "View details", "OK", [this, first] { open_mod(first); });
    }

    void mods(App& app) {
        App* a = &app;
        rows_.action(tr("Install mod", "安装 Mod", "安裝 Mod", "Modをインストール"), gt3r::platform::is_mobile() ? ".zip" : tr("Choose or drop a ZIP file", ".zip 文件或拖放至此", ".zip 檔案或拖放至此", ".zip を選択またはドロップ"), tr("choose file", "选择文件", "選擇檔案", "選択"), [this, a] { archive_.open_file(*a, kZipFilters, SDL_arraysize(kZipFilters)); });
        rows_.action(tr("Browse Mods", "在线浏览 Mod 商店", "線上瀏覽 Mod 商店", "Mod をオンライン検索"), "GameBanana", tr("browse", "浏览", "瀏覽", "閲覧"), [this, a] {
            browser_.open(kGameBananaGame, a->data_dir(), a->window(), a->vfs(), a->config(), mod_callbacks(*a));
        });
        rows_.action(tr("Mods folder", "Mods 目录", "Mods 目錄", "Modフォルダ"), app.mods_dir(), tr("open", "打开", "開啟", "開く"), [this, a] { show(*a, a->mods_dir()); });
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
        rows_.action(tr("Save the game's textures", "导出游戏原始贴图", "匯出遊戲原始貼圖", "標準テクスチャを書き出し"),
                     tr("for making a pack", "用于制作高清贴图包", "用於製作高畫質貼圖包", "パック作成用"),
                     tr("save them", "导出", "匯出", "書き出し"), [this, a] {
            question_.ask(tr("Save the game's textures?", "导出全部游戏原始贴图？", "匯出全部遊戲原始貼圖？", "標準テクスチャを書き出しますか？"),
                          {tr("Every car's, course's and figure's texture as a PNG picture,", "将所有车辆、赛道与人物贴图导出为 PNG（耗时数分钟，约占 1 GB），", "將所有車輛、賽道與人物貼圖匯出為 PNG（耗時數分鐘，約佔 1 GB），", "全車種・コース・人物テクスチャをPNG出力（数分・約1GB）："),
                           tr("a few minutes and about a gigabyte, into", "保存路径：", "儲存路徑：", "保存先："), Ui::elide(dump_dir(*a), 340)},
                          tr("Save", "开始导出", "開始匯出", "書き出し"), tr("Cancel", "取消", "取消", "キャンセル"),
                          [this, a] { dump_.start(*a, dump_dir(*a)); });
        });
        rows_.action(tr("Add a PCSX2 texture pack", "添加 PCSX2 高清贴图包", "新增 PCSX2 高畫質貼圖包", "PCSX2テクスチャパック追加"),
                     tr("folder or ZIP", "文件夹或 ZIP", "資料夾或 ZIP", "フォルダまたはZIP"),
                     tr("choose a source", "选择来源", "選擇來源", "選択"), [this, a] {
            if (pack_picking_ || save_picking_ || job_ || dump_.running()) return;
            question_.ask(tr("Add a PCSX2 texture pack", "添加 PCSX2 高清贴图包", "新增 PCSX2 高畫質貼圖包", "PCSX2テクスチャパック追加"),
                          {tr("Choose a folder to use it in place, or a ZIP to unpack into Mods.", "选择已有文件夹直接挂载，或选择 ZIP 解压到 Mods 目录。", "選擇已有資料夾直接掛載，或選擇 ZIP 解壓到 Mods 目錄。", "フォルダを直接指定するか、ZIPをModsに展開します。")},
                          tr("Choose ZIP", "选择 ZIP", "選擇 ZIP", "ZIPを選択"), tr("Choose folder", "选择文件夹", "選擇資料夾", "フォルダを選択"),
                          [this, a] { archive_.open_file(*a, kZipFilters, SDL_arraysize(kZipFilters)); },
                          [this, a] {
                              if (a->scripted()) {
                                  if (const char* path = SDL_getenv("GT4R_DIALOG")) register_pack(*a, path);
                                  return;
                              }
                              pack_picking_ = gt3r::platform::start_folder_pick(a->window(), "", gt3r::platform::FolderUse::Saves);
                              if (!pack_picking_) say(tr("A folder picker could not be shown.", "无法打开文件夹选择器。", "無法開啟資料夾選擇器。", "フォルダ選択を開けませんでした。"), true);
                          });
        });
        rows_.action(tr("Car sound editor", "车辆声浪编辑器", "車輛聲浪編輯器", "エンジン音エディター"),
                     tr("Build engine and exhaust banks", "自制引擎与排气声浪音色库", "自製引擎與排氣聲浪音色庫", "エンジン・排気サウンド作成"),
                     tr("open", "打开", "開啟", "開く"), [this, a] {
            if (!sound_editor_) sound_editor_ = std::make_unique<SoundEditor>(a->audio().voices());
            list_row_ = rows_.selected;
            list_first_ = rows_.scroll.first;
            rows_.selected = rows_.scroll.first = 0;
            editing_sound_ = true;
            message_.clear();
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
        rows_.heading(tr("Mods higher in the list take priority", "已安装列表（靠前的 Mod 优先级更高）", "已安裝列表（靠前的 Mod 優先級更高）", "インストール済み（上が優先されます）"));
        for (const settings::ModPlace& place : places(app))
            for (const gt3r::ModInfo& m : app.vfs()->mods())
                if (m.id == place.id) {
                    const std::string name = m.version.empty() ? m.name : m.name + "  " + m.version;
                    auto open = [this, id = m.id] { open_mod(id); };
                    const auto* ext = app.overlays.find(m.id);
                    const bool single = ext && standalone_overlay(m);
                    PageRow& r = single
                        ? rows_.action(name, !ext->error.empty() ? tr("Error", "错误", "錯誤", "エラー") : ext->active ? tr("On", "开", "開", "オン") : tr("Off", "关", "關", "オフ"), tr("settings", "设置", "設定", "設定"), open)
                        : rows_.choice(name, {tr("Disabled", "已禁用", "已停用", "無効"), tr("Enabled", "已启用", "已啟用", "有効")}, m.enabled, [this, a, id = m.id](size_t i) { enable_mod(*a, id, i == 1); });
                    if (!single) {
                        r.value = (m.for_disc ? r.value : std::string(tr("Incompatible disc", "适用于其他光盘", "適用於其他光碟", "別ディスク用"))) + "   " + contents(m);
                        if (format_warnings_.count(m.id)) r.value += tr("   Warning", "   警告", "   警告", "   警告"), r.bad = true;
                        r.enabled = true;
                        if (!m.for_disc) r.change = nullptr;
                        r.press = open;
                        r.press_hint = tr("open", "详情", "詳情", "詳細");
                    }
                    const int index = int(rows_.rows.size()) - 1;
                    if (m.id == focus_mod_) rows_.selected = index, rows_.reveal();
                    const bool readonly_mod = m.root.rfind("romfs:/", 0) == 0 || m.root.rfind("dlc2:/", 0) == 0 || m.root.rfind("dlc3:/", 0) == 0;
                    if (m.for_disc && !readonly_mod && rows_.selected == index) selected_mod_ = m.id;
                    if (!readonly_mod)
                        r.other = [this, a, id = m.id] { ask_remove(*a, id); }, r.other_hint = tr("Remove mod", "卸载 Mod", "移除 Mod", "Modを削除");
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

    void configure_mod(App& app, const std::string& id) {
        if (const auto* m = find(app, id); m && m->for_disc)
            editor_.open(app.window(), app.mods_dir(), *app.vfs(), app.config(), *m, mod_callbacks(app));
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
        const bool from_dlc2 = m->root.rfind("dlc2:/", 0) == 0;
        const bool builtin = from_dlc2 || m->root.rfind("romfs:/", 0) == 0 || m->root.rfind("dlc3:/", 0) == 0;
        const bool single = standalone_overlay(*m);
        if (m->for_disc) {
            if (!builtin) {
                selected_mod_ = id;
                std::string summary = std::string(tr("Priority ", "优先级 ", "優先級 ", "優先度 ")) + std::to_string(m->priority);
                if (!m->settings.empty()) summary += "   " + tr_count(m->settings.size(), "custom setting", "custom settings", "项自定义设置", "項自訂設定", "件のカスタム設定");
                else if (!m->shader_params.empty()) summary += "   " + tr_count(m->shader_params.size(), "shader parameter", "shader parameters", "项着色器参数", "項著色器參數", "件のシェーダー設定");
                rows_.action(tr("Mod settings", "Mod 参数设置", "Mod 參數設定", "Mod 設定"), summary, tr("open", "打开", "開啟", "開く"), [this, a, id] { configure_mod(*a, id); });
            }
            if (!single) rows_.choice(tr("Status", "启用状态", "啟用狀態", "有効化"), {tr("Disabled", "已禁用", "已停用", "無効"), tr("Enabled", "已启用", "已啟用", "有効")}, m->enabled, [this, a, id](size_t i) { enable_mod(*a, id, i == 1); });
        } else {
            std::string discs;
            for (const std::string& d : m->discs) discs += (discs.empty() ? "" : ", ") + d;
            rows_.info(tr("For the discs", "适用光盘", "適用光碟", "対象ディスク"), discs);
        }
        if (const auto it = format_warnings_.find(id); it != format_warnings_.end())
            for (const auto& warning : it->second) rows_.info(tr("Warning", "警告", "警告", "警告"), warning).bad = true;
        if (const auto* ext = app.overlays.find(id); ext && !ext->error.empty())
            for (const auto& line : Ui::wrap(ext->error, 500)) rows_.info(line, "").bad = true;
        const std::vector<settings::ModPlace> all = places(app);
        size_t at = 0;
        for (size_t i = 0; i < all.size(); ++i)
            if (all[i].id == id) at = i;
        if (!builtin && at > 0) rows_.action(tr("Move up", "上移优先级", "上移優先級", "上へ移動"), std::string(tr("over ", "置于上方：", "置於上方：", "上へ：")) + name_of(app, all[at - 1].id), tr("move", "上移", "上移", "移動"), [this, a, all, at] { reorder(*a, all, at, -1); });
        if (!builtin && at + 1 < all.size()) rows_.action(tr("Move down", "下移优先级", "下移優先級", "下へ移動"), std::string(tr("under ", "置于下方：", "置於下方：", "下へ：")) + name_of(app, all[at + 1].id), tr("move", "下移", "下移", "移動"), [this, a, all, at] { reorder(*a, all, at, 1); });
        if (from_dlc2) rows_.info(tr("Location", "位置", "位置", "場所"), tr("Installed via Switch DLC2", "已通过 Switch 高清贴图 DLC2 安装", "已透過 Switch 高畫質貼圖 DLC2 安裝", "Switch DLC2 としてインストール済み"));
        else if (builtin) rows_.info(tr("Location", "位置", "位置", "場所"), tr("Built into NSP RomFS", "内置于大 NSP RomFS", "內建於大 NSP RomFS", "NSP RomFS 内蔵"));
        else {
            rows_.action(tr("Its folder", "所在目录", "所在目錄", "フォルダ"), m->root, tr("open it", "打开", "開啟", "開く"), [this, a, root = m->root] { show(*a, root); });
            rows_.action(tr("Remove", "移除此 Mod", "移除此 Mod", "削除"), "", tr("remove it", "移除", "移除", "削除"), [this, a, id] { ask_remove(*a, id); });
        }
        rows_.info(tr("Holds", "包含内容", "包含內容", "内容"), contents(*m));
        if (!m->author.empty()) rows_.info(tr("By", "作者", "作者", "作者"), m->author);
        for (const std::string& line : Ui::wrap(m->description, 560)) rows_.info(line, "");
        if (campaign_count(id)) {
            rows_.heading(tr("GT Mode campaigns", "GT 生涯模式扩展", "GT 生涯模式擴充", "GTモードキャンペーン"));
            for (const auto& c : campaigns_) {
                if (c.mod != id) continue;
                rows_.info(c.name, c.problem.empty() ? c.id : c.problem).bad = !c.problem.empty();
                if (!c.discs.empty()) rows_.info("Disc", campaign::join(c.discs, " or "));
                if (!c.parents.empty()) rows_.info("Parent campaigns", campaign::join(c.parents));
                if (!c.mods.empty()) rows_.info("Required mods", campaign::join(c.mods));
                if (!c.liveries.empty()) rows_.info("Required liveries", campaign::join(c.liveries));
            }
            rows_.info("Start a campaign", "Saved games > New game");
        }
        mod_shader_errors(app, *m);
        mod_makers(app, *m);
        mod_cars(app, *m);
        mod_events(app, *m);
    }
    // A mod's shader passes that are not drawn (the engine's render/mod_shaders.h), each with the first of the compiler's
    // messages (all of them in the log).
    void mod_shader_errors(App& app, const gt3r::ModInfo& m) {
        gt3r::render::ModShaders* shaders = app.gpu() ? app.gpu()->mod_shaders() : nullptr;
        if (!shaders || !m.active()) return;
        for (const gt3r::render::ModShaders::Error& e : shaders->errors()) {
            if (std::find(m.shaders.begin(), m.shaders.end(), e.path) == m.shaders.end()) continue;
            const size_t slash = e.path.find_last_of("/\\");
            rows_.info((slash == std::string::npos ? e.path : e.path.substr(slash + 1)) + tr(" is not drawn", " 未生效", " 未生效", " は描画されません"), e.message.substr(0, e.message.find('\n')));
        }
    }
    // A mod's events (formats/db/mod_events.h): each one's title and hall, or why it is not in the game, and what of its file
    // this game does otherwise or leaves out.
    void mod_events(App& app, const gt3r::ModInfo& m) {
        if (m.events.empty()) return;
        rows_.heading(tr("Its events", "包含赛事", "包含賽事", "収録イベント"));
        db::SpecDb* sdb = m.active() ? app.db() : nullptr;
        if (!sdb) {
            rows_.info(tr_count(m.events.size(), "event", "events", "个赛事", "個賽事", "イベント"), m.active() ? tr("the disc's car database is not read", "未读取光盘数据库", "未讀取光碟資料庫", "DB未読込") : tr("not used", "未启用", "未啟用", "無効"));
            return;
        }
        if (sdb->prologue()) {
            rows_.info(tr_count(m.events.size(), "event", "events", "个赛事", "個賽事", "イベント"), tr("Gran Turismo 4 Prologue takes no mod events", "《GT4 序章》不支持 Mod 赛事", "《GT4 序章》不支援 Mod 賽事", "プロローグはModイベント非対応"));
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
        rows_.heading(tr("Its makers", "包含厂商", "包含廠商", "収録メーカー"));
        db::SpecDb* sdb = m.active() ? app.db() : nullptr;
        if (!sdb) {
            rows_.info(tr_count(m.makers.size(), "maker", "makers", "个厂商", "個廠商", "メーカー"), m.active() ? tr("the disc's car database is not read", "未读取光盘数据库", "未讀取光碟資料庫", "DB未読込") : tr("not used", "未启用", "未啟用", "無効"));
            return;
        }
        if (sdb->prologue()) {
            rows_.info(tr_count(m.makers.size(), "maker", "makers", "个厂商", "個廠商", "メーカー"), tr("Gran Turismo 4 Prologue takes no mod makers", "《GT4 序章》不支持 Mod 厂商", "《GT4 序章》不支援 Mod 廠商", "プロローグはModメーカー非対応"));
            return;
        }
        for (const db::ModMakers::Status& s : sdb->mod_makers().statuses()) {
            if (s.mod != m.id) continue;
            const db::ModMakerDef* def = s.error.empty() ? sdb->mod_makers().by_key(s.key) : nullptr;
            const bool replaced = s.error.empty() && def && def->file != s.file; // (a later mod's file of the same key)
            rows_.info(s.name.empty() ? s.key : s.name, !s.error.empty() ? s.error : replaced ? std::string(tr("replaced by ", "已被覆盖：", "已被覆蓋：", "上書き元：")) + def->mod : s.warnings.empty() ? std::string(tr("in the game", "已生效", "已生效", "有効")) : std::string(tr("in the game; ", "已生效；", "已生效；", "有効；")) + s.warnings.front());
            if (s.error.empty())
                for (size_t i = 1; i < s.warnings.size() && i < 4; ++i) rows_.info("", s.warnings[i]);
        }
    }
    // A mod's cars (formats/db/mod_cars.h): each one's name, or why it is not in the game.
    void mod_cars(App& app, const gt3r::ModInfo& m) {
        if (m.cars.empty()) return;
        rows_.heading(tr("Its cars", "包含车辆", "包含車輛", "収録車種"));
        db::SpecDb* sdb = m.active() ? app.db() : nullptr;
        if (!sdb) {
            rows_.info(tr_count(m.cars.size(), "car", "cars", "辆车", "輛車", "車種"), m.active() ? tr("the disc's car database is not read", "未读取光盘数据库", "未讀取光碟資料庫", "DB未読込") : tr("not used", "未启用", "未啟用", "無効"));
            return;
        }
        if (sdb->prologue()) {
            rows_.info(tr_count(m.cars.size(), "car", "cars", "辆车", "輛車", "車種"), tr("Gran Turismo 4 Prologue takes no mod cars", "《GT4 序章》不支持 Mod 车辆", "《GT4 序章》不支援 Mod 車輛", "プロローグはMod車種非対応"));
            return;
        }
        for (const db::ModCarStatus& c : sdb->mod_cars().statuses()) {
            if (c.mod != m.id) continue;
            rows_.info(c.name.empty() ? c.label : c.name, c.loaded() ? (c.warnings.empty() ? std::string(tr("in the game", "已生效", "已生效", "有効")) : std::string(tr("in the game; ", "已生效；", "已生效；", "有効；")) + c.warnings.front()) : c.error);
            if (c.loaded())
                for (size_t i = 1; i < c.warnings.size() && i < 4; ++i) rows_.info("", c.warnings[i]);
        }
    }

    std::string name_of(App& app, const std::string& id) const {
        const gt3r::ModInfo* m = find(app, id);
        return m ? m->name : id;
    }

    void reorder(App& app, const std::vector<settings::ModPlace>& all, size_t at, int direction) {
        try {
            // Keep the same reset baseline as edits made in Mod settings.
            for (const settings::ModPlace& p : settings::move_mod(all, at, direction)) {
                auto edit = gt3r::read_mod_settings(app.mods_dir(), p.id);
                edit.fields.front().value = std::to_string(p.priority);
                gt3r::save_mod_settings(app.mods_dir(), p.id, edit, std::atomic<bool>{false});
            }
        } catch (const std::exception& e) {
            say(e.what(), true);
        }
        app.rescan_mods();
    }

    void ask_remove(App& app, const std::string& id) {
        App* a = &app;
        const gt3r::ModInfo* m = find(app, id);
        if (!m) return;
        const char* message = campaign_count(id)
            ? tr("All mod files and drafts will be deleted. Saves stay.", "该 Mod 的所有文件和草稿都将被删除（存档保留）。", "該 Mod 的所有檔案和草稿都將被刪除（存檔保留）。", "Modファイルと下書きを削除します（セーブは残ります）。")
            : tr("This will delete the mod folder and all its contents.", "该 Mod 目录及其所有文件将被删除：", "該 Mod 目錄及其所有檔案將被刪除：", "このフォルダと中身をすべて削除します：");
        question_.ask(std::string(tr("Remove ", "确认移除 ", "確認移除 ", "削除しますか：")) + m->name + "?",
                      {message, Ui::elide(m->root, 340)},
                      tr("Remove", "删除", "刪除", "削除"), tr("Keep", "保留", "保留", "キャンセル"), [this, a, id] {
            std::string error;
            a->course_ahead().forget(); // (it may be reading the mod's files)
            if (gt3r::remove_mod_folder(a->mods_dir(), id, &error)) say(tr("Removed.", "已移除。", "已移除。", "削除しました。"));
            else say(error, true);
            mod_.clear();
            a->rescan_mods();
        });
    }

    void install(App& app, const std::string& path) {
        if (job_ || dump_.running()) return;
        page_ = kMods, mod_.clear(), sections_.focused = false;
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
        say(tr("Texture pack added.", "已添加高清贴图包。", "已新增高畫質貼圖包。", "テクスチャパックを追加しました。"));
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
                else if (answer->kind != Kind::Cancelled) say(tr("Could not keep access to the selected folder.", "无法保持对所选目录的访问权限。", "無法保持對所選目錄的存取權限。", "選択したフォルダへのアクセス権を保持できませんでした。"), true);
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
                if (lines.size() < 6)
                    lines.push_back(m.name + (m.version.empty() ? "" : " " + m.version) +
                                    (m.replaces ? std::string(tr("  (replaces ", "  （将替换 ", "  （將替換 ", "  （置換：")) +
                                                      (m.installed_version.empty()
                                                           ? std::string(tr("the one there", "已安装版本", "已安裝版本", "既存バージョン"))
                                                           : m.installed_version) +
                                                      tr(")", "）", "）", "）")
                                                : ""));
            }
            if (!replaces) {
                job_->install();
                break;
            }
            asked_ = true;
            question_.ask(tr("Replace what is installed?", "是否覆盖已安装的同款 Mod？", "是否覆蓋已安裝的同款 Mod？", "既存のModを上書きしますか？"),
                          lines, tr("Replace", "覆盖", "覆蓋", "上書き"), tr("Cancel", "取消", "取消", "キャンセル"), [this] { job_->install(), asked_ = false; });
            break;
        }
        case InstallJob::Stage::Done: {
            std::string names;
            for (const gt3r::ArchiveMod& m : job_->plan().mods) {
                names += (names.empty() ? "" : ", ") + m.name;
                check_installed_.insert(m.id);
            }
            job_.reset();
            app.rescan_mods();
            say(std::string(tr("Installed: ", "已安装：", "已安裝：", "インストール完了：")) + names);
            break;
        }
        case InstallJob::Stage::Failed:
            say(std::string(tr("Not installed: ", "安装失败：", "安裝失敗：", "インストール失敗：")) + job_->error(), true);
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
    bool look_again_ = true, discs_known_ = false, message_bad_ = false, previewing_ = false, asked_ = false;
    bool bench_results_ = false, bench_running_ = false; // (the benchmark's results page; a run seen going)
    std::string page_title_, select_label_; // a sub-page's name in the title; the row to select when the page is built next
    bool song_list_ = false, music_picking_ = false, music_refused_ = false; // (Your music)
    PageRows rows_;
    gt3r::MenuSections sections_;
    UiRect stop_{};
    PageQuestion question_;
    std::vector<Known> discs_;
    gt3r::ModBrowser browser_;
    gt3r::ModSettingsEditor editor_;
    std::string selected_mod_, focus_mod_;
    std::unique_ptr<SoundEditor> sound_editor_;
    bool editing_sound_ = false;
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
    std::optional<u32> mods_seen_;
    std::set<std::string> check_installed_;
    std::map<std::string, std::set<std::string>> format_warnings_;
    std::vector<campaign::Manifest> campaigns_;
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
