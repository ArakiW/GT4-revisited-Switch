// The home screen with a disc open, and its Developer tools: the cars and courses by name, the menu
// pages, the asset browser.

#include "gt4r/app/app.h"
#include "gt4r/app/suspend_resume.h"
#include "gt4r/app/ui_lang.h"
#include "gt4r/settings/wheel_choice.h"
#include "gt4r/app/screen_saves.h"
#include "gt4r/app/page.h"
#include "gt4r/race/suspend_ux.h"

#include "base/log.h"
#include "gt4r/formats/course/course_file.h"
#include "gt4r/formats/model/car_model.h"
#include "gt4r/formats/model/mdls.h"
#include "gt4r/menu/project.h"
#include "gt4r/net/identity.h"
#include "gt4r/platform/memory.h"
#include "disc/disc.h"
#include "gt4r_version.h"

#include <algorithm>

namespace gt4r {

namespace {

// The 3D viewer over the database's cars: each car's showroom model (car/menu/<model>), else its
// race model (car/lod/<model>).
std::unique_ptr<Screen> make_cars_screen(App& app) {
    std::vector<db::CarEntry> cars = app.db()->cars();
    std::vector<std::string> items;
    for (const db::CarEntry& c : cars) items.push_back(c.name.empty() ? c.label : c.name);
    return make_model_viewer(tr("Cars", "车辆", "車輛", "車種"), std::move(items), [cars](App& a, size_t i) {
        const db::CarEntry& c = cars[i];
        // The showroom model (its paints inside), else the race model with its paint file.
        for (const char* folder : {"car/menu/", "car/lod/"}) {
            const std::optional<Bytes> data = a.vfs()->read(folder + c.model);
            if (!data || !car::CarFile::is_car(*data)) continue;
            const std::optional<Bytes> pat = a.vfs()->read(folder + c.model + ".pat");
            db::SpecDb::WheelLayout l;
            car::Wheels w;
            if (a.db()->car_wheels(c.label, l)) {
                w.wheelbase = l.wheelbase;
                for (int k = 0; k < 2; ++k) w.outer_width[k] = l.outer_width[k], w.tire_diameter[k] = l.tire_diameter[k], w.tire_width[k] = l.tire_width[k];
            }
            return car::build_car(*data, pat ? ByteSpan(*pat) : ByteSpan{}, &w, car::Options{}, c.label);
        }
        throw FormatError("This car has no model on the disc (" + c.model + ").");
    });
}

// The same over the courses that have a file (crs/<label>).
std::unique_ptr<Screen> make_courses_screen(App& app) {
    std::vector<db::CourseEntry> courses;
    for (db::CourseEntry& c : app.db()->courses())
        if (app.vfs()->exists("crs/" + c.label)) courses.push_back(std::move(c));
    std::vector<std::string> items;
    for (const db::CourseEntry& c : courses) items.push_back(c.name.empty() || c.name == c.label ? c.label : c.name + "  (" + c.label + ")");
    return make_model_viewer(tr("Courses", "赛道", "賽道", "コース"), std::move(items), [courses](App& a, size_t i) {
        const std::optional<Bytes> data = a.vfs()->read("crs/" + courses[i].label);
        if (!data) throw FormatError("Could not read crs/" + courses[i].label);
        course::ModelOptions o;
        o.sky = true;
        return course::build_course_model(*data, o, courses[i].label);
    });
}

// The home screen, GT4 Revisited's own menu (developer_ false): the game, Quick race, Online battle, its saves, the settings, the controls, the mods, the
// save editor, the disc library, Language, Quit; Developer tools (developer_ true): the disc's cars, courses and
// menu pages, the asset browser and a race set up by hand.
class HubScreen : public Screen {
public:
    explicit HubScreen(bool developer) : developer_(developer) {}

    bool menu_input_any_device() const override { return true; } // (a way to Settings whatever the controllers are set to)
    bool update_prompts() const override { return true; }      // (the update dialog at startup: app/updates.h)

    void update(App& app, double) override {
        const MenuInput& m = app.menu();
        const std::string stamp = !developer_ && app.disc() ? suspend_saves_of(app).stamp() : std::string();
        if (items_.empty() || disc_ != app.disc() || stamp != suspend_stamp_ || built_lang_ != app.language()) {
            suspend_stamp_ = stamp;
            build(app);
        }
        sel_ = std::clamp(sel_ + m.vertical(), 0, int(items_.size()) - 1);
        // Allow Left/Right on the Language row directly from the Hub screen!
        if (!items_.empty() && items_[size_t(sel_)].action == 33) {
            if (const int h = m.horizontal()) {
                const int n = int(UiLang::Count);
                const int next = (int(app.language()) + h + n) % n;
                app.set_language(static_cast<UiLang>(next));
                items_.clear();
                return;
            }
        }
        bool press = m.pressed(PadButton::Cross);
        for (const RowPointer::Hit& h : mouse_.read(app)) sel_ = h.row, press = press || h.click;
        if (developer_ && m.pressed(PadButton::Triangle)) return app.pop();
        if (press) {
            try {
                switch (items_[size_t(sel_)].action) {
                case 0: app.push(make_cars_screen(app)); break;
                case 1: app.push(make_courses_screen(app)); break;
                case 2: app.push(make_browser_screen()); break;
                case 29: app.push(make_wheel_choice_screen()); break;
                case 31: { // Resolution beside the frame rate: on / off
                    settings::Video v = app.video();
                    v.fps_resolution = !v.fps_resolution;
                    app.set_video(v);
                    break;
                }
                case 3: app.show_open_dialog(); break;
                case 5: app.push(make_menu_viewer(app)); break;
                case 6: app.push(make_race_screen(app)); break;
                case 7: app.push(make_game_screen(app)); break;
                case 32: app.push(make_suspended_screen(app)); break;
                case 26: app.push(make_quick_race_screen(app)); break;
                case 30: app.push(make_event_creator_screen(app)); break;
                case 28: app.push(make_online_game_screen(app)); break;
                case 8: app.push(make_controls_screen(app)); break;
                case 9: app.push(make_saves_screen(app)); break;
                case 22: app.push(make_save_editor(app)); break;
                case 27: app.push(make_database_screen(app)); break;
                case 20: app.push(make_settings_screen(app)); break;
                case 21: app.push(make_settings_screen(app, kModsPage)); break;
                case 23: app.push(make_hub_screen(true)); break;
                case 25: app.push(make_settings_screen(app, kDiscPage)); break;
                case 33: {
                    const int n = int(UiLang::Count);
                    app.set_language(static_cast<UiLang>((int(app.language()) + 1) % n));
                    break;
                }
                case 24: app.pop(); return;
                default: app.quit(); break;
                }
                error_.clear();
                items_.clear(); // (the notes as they are when this page is back)
            } catch (const std::exception& e) {
                error_ = e.what();
                LOG_WARN("Home screen: %s", e.what());
            }
        }
    }

    void render(App& app, Ui& ui) override {
        if (developer_) page_header(app, ui, tr("DEVELOPER TOOLS", "开发者工具", "開發者工具", "開発者ツール"), GT4R_VERSION);
        else ui.header("GT4 REVISITED", GT4R_VERSION); // (the bottom of the app: nothing to go back to)
        const DiscInfo& d = app.disc()->info();
        ui.text(24, 32, d.description, colors::kAccent);
        const char* disc_note = d.verified ? ""
                              : d.modified ? tr("  (modified release)", "  （修改版镜像）", "  （修改版映像）", "  （改変コピー）")
                                           : tr("  (unknown release, compatibility may vary)", "  （未经验证版本：部分功能可能异常）", "  （未經驗證版本：部分功能可能異常）", "  （未検証リリース：一部動作しない場合があります）");
        ui.text(24, 44, (d.serial.empty() ? std::string() : gt3r::short_serial(d.serial) + "  v" + d.version) + disc_note, colors::kDim);
        const float row = items_.size() > 12 ? 19.0f : items_.size() > 11 ? 20.0f : 22.0f;
        const float y0 = items_.size() > 12 ? 66.0f : 76.0f;
        mouse_.begin();
        for (size_t i = 0; i < items_.size(); ++i) {
            const float y = y0 + float(i) * row;
            const bool on = int(i) == sel_;
            ui.fill_round(20, y - 4, 300, row - 3, 4, on ? colors::kHighlight : colors::kPanel);
            ui.text(30, y + 1, items_[i].label, on ? colors::kText : colors::kDim);
            const std::string note = (items_[i].action == 33 && on) ? "< " + items_[i].note + " >" : items_[i].note;
            ui.text_right(312, y + 1, Ui::elide(note, 190), (items_[i].action == 33 && on) ? colors::kAccent : colors::kDim);
        }
        mouse_.rows(0, 0, int(items_.size()), 20, y0 - 4, 300, row);
        float y = 76;
        if (!items_.empty())
            for (const std::string& line : Ui::wrap(items_[size_t(std::clamp(sel_, 0, int(items_.size()) - 1))].help, 280)) ui.text(340, y, line, colors::kText), y += 12;
        y += 10;
        if (!developer_) {
            const char* back_tip = d.game == Game::Prologue
                ? (app.touch_ui()
                    ? tr("Tap GT4R menu on the title screen to return here.",
                         "游戏中点击标题旁的 GT4R menu 即可返回此处。",
                         "遊戲中點擊標題旁的 GT4R menu 即可返回此處。",
                         "ゲーム中、タイトル横の GT4R menu をタップするとここに戻ります。")
                    : tr("On the title screen, press {Select} or click GT4R menu to return here.",
                         "在游戏标题画面按 {Select}，或点击标题旁的 GT4R menu 即可返回此处。",
                         "在遊戲標題畫面按 {Select}，或點擊標題旁的 GT4R menu 即可返回此處。",
                         "ゲームのタイトル画面で {Select} を押すか、横の GT4R menu を選ぶとここに戻ります。"))
                : (app.touch_ui()
                    ? tr("Tap GT4R menu on the title screen or the GT Mode map to return here.",
                         "游戏中点击标题或 GT 生涯地图旁的 GT4R menu 即可返回此处。",
                         "遊戲中點擊標題或 GT 生涯地圖旁的 GT4R menu 即可返回此處。",
                         "ゲーム中、タイトルや GT モードのマップ横の GT4R menu をタップするとここに戻ります。")
                    : d.mod == DiscMod::SpecII // Select opens the Quick Menu on the map.
                        ? tr("To return here, press {Select} on the title screen. You can also click GT4R menu there or on the GT Mode map.",
                             "在标题画面按 {Select}，或点击标题与 GT 生涯地图旁的 GT4R menu 即可返回此处。",
                             "在標題畫面按 {Select}，或點擊標題與 GT 生涯地圖旁的 GT4R menu 即可返回此處。",
                             "タイトル画面で {Select} を押すか、タイトルや GT モード地図横の GT4R menu を選ぶとここに戻ります。")
                        : tr("To return here, press {Select} or click GT4R menu on the title screen or GT Mode map.",
                             "在标题画面或 GT 生涯地图按 {Select}，或点击一旁的 GT4R menu 即可返回此处。",
                             "在標題畫面或 GT 生涯地圖按 {Select}，或點擊一旁的 GT4R menu 即可返回此處。",
                             "タイトル画面や GT モード地図で {Select} を押すか、横の GT4R menu を選ぶとここに戻ります。"));
            for (const std::string& line : Ui::wrap(back_tip, 280))
                ui.text(340, y, line, colors::kDim), y += 12;
        }
        y += 8;
        if (!d.problem.empty())
            for (const std::string& line : Ui::wrap(d.problem, 280)) ui.text(340, y, line, colors::kBad), y += 12;
        if (platform::is_low_memory_applet()) {
            const platform::MemoryInfo mem = platform::memory_info();
            const std::string mb = std::to_string(mem.available / (1024 * 1024));
            const std::string warn =
                ui_lang() == UiLang::ZhCn ? "警告：相册低内存模式（" + mb + " MB），请安装 gt4r.nsp 或按住 R 打开游戏获取 3.28 GB 内存（已自动暂停高清贴图包）。"
              : ui_lang() == UiLang::ZhTw ? "警告：相簿低記憶體模式（" + mb + " MB），請安裝 gt4r.nsp 或按住 R 開啟遊戲取得 3.28 GB 記憶體（已自動暫停高畫質貼圖包）。"
              : ui_lang() == UiLang::Ja   ? "警告：アプレット低メモリモード（" + mb + " MB）。gt4r.nsp または R長押し起動で 3.28 GB メモリを使用してください（HDテクスチャ一時停止中）。"
                                          : "LOW RAM APPLET MODE (" + mb + " MB): Install gt4r.nsp or hold R on any game for full 3.28 GB RAM (HD texture packs paused to avoid crashes).";
            for (const std::string& line : Ui::wrap(warn, 280)) ui.text(340, y + 4, line, colors::kBad), y += 12;
            y += 4;
        }
        const std::string error = error_.empty() ? app.last_error() : error_; // (or the disc image that could not be opened)
        for (const std::string& line : Ui::wrap(error, 280)) ui.text(340, y + 8, line, colors::kBad), y += 12;
        const bool on_lang = !items_.empty() && items_[size_t(std::clamp(sel_, 0, int(items_.size()) - 1))].action == 33;
        ui.footer(developer_ ? tr("{Up/Down}: select  {Cross}: open  {Triangle}: back",
                                  "{Up/Down}: 选择  {Cross}: 打开  {Triangle}: 返回",
                                  "{Up/Down}: 選擇  {Cross}: 開啟  {Triangle}: 返回",
                                  "{Up/Down}: 選択  {Cross}: 開く  {Triangle}: 戻る")
                  : on_lang  ? tr("{Up/Down}: select  {Left/Right} / {Cross}: switch language",
                                  "{Up/Down}: 选择  {Left/Right} / {Cross}: 切换语言",
                                  "{Up/Down}: 選擇  {Left/Right} / {Cross}: 切換語言",
                                  "{Up/Down}: 選択  {Left/Right} / {Cross}: 言語切替")
                             : tr("{Up/Down}: select  {Cross}: open",
                                  "{Up/Down}: 选择  {Cross}: 打开",
                                  "{Up/Down}: 選擇  {Cross}: 開啟",
                                  "{Up/Down}: 選択  {Cross}: 開く"));
    }

private:
    struct Item {
        std::string label, note, help;
        int action;
    };
    void build(App& app) {
        items_.clear();
        disc_ = app.disc();
        built_lang_ = app.language();
        if (!developer_) {
            const bool prologue = app.disc()->info().game == Game::Prologue;
            items_.push_back({tr("Play", "开始游戏", "開始遊戲", "ゲームを始める"), "",
                              prologue ? tr("Gran Turismo 4 Prologue from the start: the opening movie, then the title.",
                                            "从头启动《跑车浪漫旅 4 序章》：开场动画与标题画面（含中文配音驾驶学院）。",
                                            "從頭啟動《跑車浪漫旅 4 序章》：開場動畫與標題畫面（含中文配音駕駛學院）。",
                                            "グランツーリスモ4 プロローグを最初から起動します。")
                                       : tr("Gran Turismo 4 from the start: the opening movie, then the title.",
                                            "从头启动《跑车浪漫旅 4》：开场动画与标题画面。",
                                            "從頭啟動《跑車浪漫旅 4》：開場動畫與標題畫面。",
                                            "グランツーリスモ4を最初から起動します。"),
                              7});
            if (!prologue) {
                const auto runs = suspend_saves_of(app).runs(race::suspend::RunList::IncludeOlder);
                if (!runs.empty()) {
                    const bool older = runs.front().older_format();
                    items_.push_back({older ? tr("Suspended race", "旧版中途比赛", "舊版中途比賽", "中断レース(旧形式)")
                                            : tr("Resume race", "继续中途比赛", "繼續中途比賽", "中断レースを再開"),
                                      race::suspend::run_title(runs.front()),
                                      older ? tr("Use the version that saved this race to continue it.",
                                                 "此中途存档由旧版本保存，请使用原版本继续。",
                                                 "此中途存檔由舊版本儲存，請使用原版本繼續。",
                                                 "このレースを保存したバージョンで再開してください。")
                                            : tr("Continue a suspended race.",
                                                 "继续之前中断保存的比赛。",
                                                 "繼續之前中斷儲存的比賽。",
                                                 "中断保存したレースを再開します。"),
                                      32});
                }
            }
            items_.push_back({tr("Quick race", "快速比赛", "快速比賽", "クイックレース"), "",
                              prologue ? tr("Arcade's single race on any of its courses with any of its cars. Nothing is saved to your game.",
                                            "在任意赛道用任意车辆进行街机单人比赛（不写入存档）。",
                                            "在任意賽道用任意車輛進行街機單人比賽（不寫入存檔）。",
                                            "任意のコースと車種でアーケードのシングルレースを走ります（セーブされません）。")
                                       : tr("Any event of the game with any car: Gran Turismo mode's races, the license tests, the missions and Arcade's single race. Nothing is unlocked and nothing is saved to your game.",
                                            "使用任意车辆体验 GT 生涯赛事、驾照考试、任务挑战与街机单人赛（不解锁进度且不写入存档）。",
                                            "使用任意車輛體驗 GT 生涯賽事、駕照考試、任務挑戰與街機單人賽（不解鎖進度且不寫入存檔）。",
                                            "任意の車種でGTモードのレース、ライセンス、ミッション、アーケードを体験できます（セーブされません）。"),
                              26});
            if (!prologue)
                items_.push_back({tr("Event creator", "赛事编辑器", "賽事編輯器", "イベント作成"), "",
                                  tr("Make your own Gran Turismo mode events: courses, opponents, prizes and a picture for each.",
                                     "自定义创建 GT 生涯赛事：自由设定赛道、对手、奖金奖车与赛事封面。",
                                     "自訂建立 GT 生涯賽事：自由設定賽道、對手、賞金賞車與賽事封面。",
                                     "GTモードの独自イベントを作成します：コース、ライバル、賞金・賞品車、サムネイルを設定。"),
                                  30});
            if (net::online_disc(app.disc()->info()))
                items_.push_back({tr("Online battle", "联机对战", "連線對戰", "オンライン対戦"), "",
                                  tr("Race other players over the local network or the internet: open a lobby, join one by its code, or find one on the local network.",
                                     "通过局域网或互联网与其他玩家联机竞速：创建房间、输入房间码加入或搜索局域网房间。",
                                     "透過區域網路或網際網路與其他玩家連線競速：建立房間、輸入房間碼加入或搜尋區域網路房間。",
                                     "LANやインターネット経由で他のプレイヤーと対戦します。"),
                                  28});
            items_.push_back({tr("Saved games", "存档管理", "存檔管理", "セーブデータ"), "",
                              tr("Your games: load one, start a new one beside the others, delete one, or move one to or from a PlayStation 2 memory card image.",
                                 "管理多份游戏存档：读取、新建、删除，或与 PS2 记忆卡镜像互转。",
                                 "管理多份遊戲存檔：讀取、新建、刪除，或與 PS2 記憶卡映像互轉。",
                                 "セーブデータの読込・新規作成・削除や、PS2メモリーカードイメージとの移行を行います。"),
                              9});
            items_.push_back({tr("Settings", "系统设置", "系統設定", "設定"), "",
                              tr("Display, sound, both players' controls, views and replays, the disc and the save folder.",
                                 "画面、音效、手柄按键、视角与回放特效、光盘切换与存档目录设置。",
                                 "畫面、音效、手把按鍵、視角與重播特效、光碟切換與存檔目錄設定。",
                                 "表示、サウンド、コントローラー、カメラ・リプレイ、ディスクとセーブフォルダを設定します。"),
                              20});
            items_.push_back({tr("Controls", "按键控制", "按鍵控制", "コントローラー"),
                              app.touch_ui() && app.input().device_name(0) == "Keyboard" ? std::string(tr("Touch screen", "触控屏幕", "觸控螢幕", "タッチスクリーン")) : app.input().device_name(0),
                              tr("Which controller drives, the race controls and your own bindings, steering, rumble, triggers and a wheel's force feedback.",
                                 "设置 1P 手柄、比赛键位自定义、转向灵敏度、震动、扳机与方向盘力反馈。",
                                 "設定 1P 手把、比賽鍵位自訂、轉向靈敏度、震動、扳機與方向盤力回饋。",
                                 "コントローラー割り当て、レース操作、ステアリング、振動、トリガーを設定します。"),
                              8});
            items_.push_back({tr("Mods", "画质包 / Mods", "畫質包 / Mods", "Mod・テクスチャ"),
                              app.vfs()->mods().empty() ? std::string() : std::to_string(app.vfs()->mods().size()),
                              tr("Install mods and texture packs, and choose which are used.",
                                 "启用或管理高清赛道贴图包与自定义 Mod。",
                                 "啟用或管理高畫質賽道貼圖包與自訂 Mod。",
                                 "ModやHDテクスチャパックの有効化・管理を行います。"),
                              21});
            items_.push_back({tr("Car database", "车辆图鉴", "車輛圖鑑", "車種データベース"), "",
                              tr("Every car of the disc: its specifications, power and torque, the tune shops' parts and the events it may enter.",
                                 "查看光盘收录的全部车辆参数、马力扭矩、改装零件与可参赛项目。",
                                 "檢視光碟收錄的全部車輛參數、馬力扭力、改裝零件與可參賽項目。",
                                 "収録されている全車種のスペック、パワー、チューニングパーツ、参戦可能なイベントを閲覧します。"),
                              27});
            items_.push_back({tr("Save editor", "存档修改器", "存檔修改器", "セーブエディター"), "",
                              tr("Change a saved game: credits, the garage, licenses, events and more. The save as it was is kept.",
                                 "直接修改存档：Cr. 金币、车库车辆、驾照与赛事进度（自动保留原始存档备份）。",
                                 "直接修改存檔：Cr. 金幣、車庫車輛、駕照與賽事進度（自動保留原始存檔備份）。",
                                 "所持金（Cr.）、ガレージ車両、ライセンス、イベント進度を編集します（元データは自動バックアップ）。"),
                              22});
            items_.push_back({tr("Discs...", "光盘切换...", "光碟切換...", "ディスク切替..."), "",
                              tr("Your disc library: switch to another disc, or scan for .iso / .chd images.",
                                 "光盘库：在《GT4》正式版与《GT4 序章》中文配音版等光盘之间一键热切换，并自动扫描目录内的全部镜像。",
                                 "光碟庫：在《GT4》正式版與《GT4 序章》中文配音版等光碟之間一鍵熱切換，並自動掃描目錄內的全部映像檔。",
                                 "ディスクライブラリ：GT4本編・プロローグ等のディスク切替やフォルダ内イメージの自動スキャンを行います。"),
                              25});
            items_.push_back({tr("Language", "界面语言", "介面語言", "表示言語"),
                              ui_lang_label(app.language()),
                              tr("Switch the GT4R menu language: English / Simplified Chinese / Traditional Chinese / Japanese.",
                                 "切换 GT4R 额外菜单界面语言：English / 简体中文 / 繁體中文 / 日本語（即时生效并自动保存）。",
                                 "切換 GT4R 額外選單介面語言：English / 简体中文 / 繁體中文 / 日本語（即時生效並自動儲存）。",
                                 "GT4R追加メニューの表示言語を切り替えます：English / 简体中文 / 繁體中文 / 日本語。"),
                              33});
            items_.push_back({tr("Developer tools", "开发者工具", "開發者工具", "開発者ツール"), "",
                              tr("Viewers for the disc's cars, courses, menu pages and files, and a race set up by hand.",
                                 "3D 车模/赛道查看器、菜单页调试、光盘资源浏览器与自定义快速发车。",
                                 "3D 車模/賽道檢視器、選單頁除錯、光碟資源瀏覽器與自訂快速發車。",
                                 "車種・コース3Dビューア、メニューページ、アセットブラウザ、手動レース設定を開きます。"),
                              23});
#if !defined(SDL_PLATFORM_IOS) // (iOS apps do not quit themselves: the app switcher closes them)
            items_.push_back({tr("Quit", "退出游戏", "結束遊戲", "終了"), "",
                              tr("Leave GT4 Revisited.", "退出 GT4 Revisited。", "離開 GT4 Revisited。", "GT4 Revisited を終了します。"),
                              4});
#endif
            return;
        }
        size_t cars = 0, courses = 0;
        try {
            if (db::SpecDb* sdb = app.db()) {
                cars = sdb->cars().size();
                for (const db::CourseEntry& c : sdb->courses()) courses += app.vfs()->exists("crs/" + c.label);
            }
        } catch (const std::exception& e) {
            error_ = e.what();
        }
        if (cars) items_.push_back({tr("Cars", "3D 车辆预览", "3D 車輛預覽", "車種ビューア"), std::to_string(cars),
                                    tr("Every car of the disc in 3D, with its paints.", "3D 查看光盘内每一辆车及其全部车漆。", "3D 檢視光碟內每一輛車及其全部車漆。", "収録されている全車種を3Dとカラーバリエーションで表示します。"), 0});
        if (courses) items_.push_back({tr("Courses", "3D 赛道预览", "3D 賽道預覽", "コースビューア"), std::to_string(courses),
                                       tr("Every course of the disc in 3D.", "3D 浏览光盘内的每一条赛道。", "3D 瀏覽光碟內的每一條賽道。", "収録されている全コースを3Dで表示します。"), 1});
        if (cars && courses && app.gpu()) items_.push_back({tr("Drive", "自定义发车", "自訂發車", "フリードライブ"), "",
                                                            tr("A race set up by hand: any course, any car, the computer's cars, the view.", "自由指定赛道、车辆、AI 车数与视角直接发车。", "自由指定賽道、車輛、AI 車數與視角直接發車。", "コース・車種・AI車・カメラを自由に選んで走行します。"), 6});
        if (const size_t menus = menu::list_projects([&app](const std::string& f) { return app.vfs()->list_dir(f); }).size())
            items_.push_back({tr("Menu pages", "菜单工程", "選單工程", "メニューページ"), tr_count(menus, "project", "projects", "个工程", "個工程", "プロジェクト"),
                              tr("The game's menu projects, one at a time, with what their scripts do.", "逐一查看游戏内置菜单工程与脚本运行状态。", "逐一檢視遊戲內建選單工程與腳本執行狀態。", "ゲームのメニュープロジェクトとスクリプトを確認します。"), 5});
        items_.push_back({tr("Asset browser", "资源浏览器", "資源瀏覽器", "アセットブラウザ"), tr_count(app.disc()->files().size(), "file", "files", "个文件", "個檔案", "ファイル"),
                          tr("The disc's files: pictures, models, sounds and tables.", "浏览光盘内全部图片、模型、音频与数据表。", "瀏覽光碟內全部圖片、模型、音訊與資料表。", "ディスク内の画像・モデル・音声・テーブルを閲覧します。"), 2});
        if (cars) {
            const size_t own = settings::load_wheel_choice(app.save_dir()).size();
            items_.push_back({tr("Car wheel texture choice", "车轮贴图选项", "車輪貼圖選項", "ホイールテクスチャ選択"),
                              own ? tr_count(own, "kept", "kept", "项保留", "項保留", "件保持") : std::string(),
                              tr("The cars whose showroom wheels keep their own texture in races; every other car's takes its race wheel's colors.",
                                 "选择在比赛中保留展厅轮毂贴图的车辆。",
                                 "選擇在比賽中保留展廳輪圈貼圖的車輛。",
                                 "レース中にショールーム用ホイールテクスチャを保持する車種を設定します。"),
                              29});
        }
        items_.push_back({tr("Resolution beside the frame rate", "帧率旁显示分辨率", "幀率旁顯示解析度", "FPS横に解像度を表示"),
                          app.video().fps_resolution ? tr("On", "开启", "開啟", "オン") : tr("Off", "关闭", "關閉", "オフ"),
                          tr("The frame rate counter (Settings > Display) shows the 3D resolution too: the dynamic resolution's now, or the 3D resolution's.",
                             "在帧率显示旁同时显示当前 3D 渲染分辨率（或实时动态分辨率）。",
                             "在幀率顯示旁同時顯示目前 3D 渲染解析度（或即時動態解析度）。",
                             "FPSカウンターの横に現在の3D解像度（動的解像度含む）を表示します。"),
                          31});
        items_.push_back({tr("Back", "返回", "返回", "戻る"), "", tr("Back to the home screen.", "返回 GT4R 主界面。", "返回 GT4R 主介面。", "ホーム画面に戻ります。"), 24});
    }
    bool developer_ = false;
    UiLang built_lang_ = UiLang::En;
    std::vector<Item> items_;
    const Disc* disc_ = nullptr;
    std::string suspend_stamp_;
    RowPointer mouse_;
    int sel_ = 0;
    std::string error_;
};

} // namespace

std::unique_ptr<Screen> make_hub_screen(bool developer) { return std::make_unique<HubScreen>(developer); }

} // namespace gt4r
