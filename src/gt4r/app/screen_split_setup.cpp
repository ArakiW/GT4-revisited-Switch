// Local 2-player split-screen setup (available across every disc: Retail GT4, GT4 Spec II, GT4 Prologue, and external Mods).
// Lets both players pick any course & any unlocked car/color, configure stacked vs side-by-side layout, toggle the Switch 60 FPS
// split performance profile, add 0..4 AI opponents, and pair 2 Switch controllers (including two single horizontal Joy-Cons).

#include "gt4r/app/app.h"
#include "gt4r/app/car_picker.h"
#include "gt4r/app/course_picker.h"
#include "gt4r/app/page.h"
#include "gt4r/app/race_common.h"
#include "gt4r/app/ui_lang.h"
#include "gt4r/input/player_controls.h"

#include "base/log.h"
#include "gt4r/menu/save_editor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

namespace gt4r {

namespace {

constexpr const char* kSection = "split_race";
constexpr int kMaxAiOpponents = 4;

#ifdef __SWITCH__
std::string format_switch_pad(const input::SwitchPadStatus& st) {
    if (!st.connected) return tr("Not connected", "未连接", "未連線", "未接続");
    if (st.kind == "handheld") return tr("Handheld Joy-Con", "掌机双侧手柄", "掌機雙側手把", "携帯モード");
    if (st.kind == "pro") return tr("Pro / Wireless Pad", "Pro / 无线手柄", "Pro / 無線手把", "Pro / 無線コントローラー");
    if (st.kind == "joy_dual") return tr("Dual Joy-Con", "双 Joy-Con", "雙 Joy-Con", "Joy-Con 2本持ち");
    if (st.kind == "joy_left") return tr("Single Joy-Con (L)", "单边横握 Joy-Con (左)", "單邊橫握 Joy-Con (左)", "Joy-Con 横持ち (L)");
    if (st.kind == "joy_right") return tr("Single Joy-Con (R)", "单边横握 Joy-Con (右)", "單邊橫握 Joy-Con (右)", "Joy-Con 横持ち (R)");
    if (st.kind == "gc") return tr("GameCube Pad", "GameCube 手柄", "GameCube 手把", "GCコントローラー");
    return tr("Connected", "已连接", "已連線", "接続済み");
}
#endif

class SplitSetupScreen : public Screen {
public:
    explicit SplitSetupScreen(App& app) : app_(app) {
        if (!app.db() || !app.vfs()) {
            error_ = tr("No disc loaded.", "尚未加载光盘。", "尚未載入光碟。", "ディスクが読み込まれていません。");
            return;
        }
        cars_ = CarCatalog::of(app);
        load_courses(app);
        load_config(app);
    }

    bool landscape_ui() const override { return true; }
    bool menu_input_any_device() const override { return true; }
    void cancel_contact() override {
        if (picking_course_) picker_.cancel_contact();
    }

    void on_event(App&, const SDL_Event& e) override {
        if (picking_course_) picker_.event(e);
    }

    void update(App& app, double dt) override {
        if (picking_course_) {
            const auto res = picker_.update();
            if (res == CoursePicker::Result::Cancelled) {
                picking_course_ = false;
                picker_.close();
            } else if (res == CoursePicker::Result::Chosen) {
                const int idx = picker_.course();
                if (idx >= 0 && size_t(idx) < courses_.size()) {
                    course_ = courses_[size_t(idx)].label;
                    save_config(app);
                }
                picking_course_ = false;
                picker_.close();
            }
            return;
        }
        const MenuInput& m = app.menu();
        build_rows(app);
        const auto done = rows_.update(app);
        if (go_) {
            auto fn = std::exchange(go_, {});
            fn();
            return;
        }
        if (done.consumed) return;
        if (m.pressed(PadButton::Start)) {
            start_race(app);
            return;
        }
        if (m.pressed(PadButton::Triangle)) {
            app.pop();
            return;
        }
    }

    void render(App& app, Ui& ui) override {
        if (picking_course_) {
            picker_.render(ui);
            return;
        }
        build_rows(app);
        const auto safe = ui.safe();
        gt3r::UiRect back{};
        const gt3r::UiRect start_button{safe.right() - 122.0f, safe.y, 118.0f, ui.header_height()};
        const bool pad = ui.menu_device() == gt3r::MenuDevice::Controller;
        gt3r::menu_header(ui, tr("2P Split-screen", "双人同屏对战", "雙人同屏對戰", "2P画面分割対戦"),
                          tr("All discs & Mods · 60 FPS", "全三盘与 Mod 通用 · 60 帧优化", "全三盤與 Mod 通用 · 60 幀最佳化", "全ディスク・Mod対応 · 60FPS最適化"),
                          pad ? nullptr : &back, tr("Back", "返回", "返回", "戻る"), start_button.x);
        app.set_back_button(back);

        auto area = gt3r::menu_body(ui);
        if (!error_.empty()) area = gt3r::menu_message(ui, area, error_, true);

        const auto& palette = ui.palette();
        const float right_w = std::clamp(area.w * 0.38f, 180.0f, 340.0f);
        area.w -= right_w;
        const float rx = area.right() + 14.0f;
        const float rw = right_w - 28.0f;
        float ry = area.y + 8.0f;

        // Course preview image
        const float prev_h = std::min(rw * 9.0f / 16.0f, 128.0f);
        if (!course_.empty() && prev_h > 40.0f) {
            const SDL_FRect dst{rx, ry, rw, prev_h};
            ui.fill(dst.x, dst.y, dst.w, dst.h, Color{16, 20, 28, 220});
            picker_.draw_preview(course_, dst);
            ry += prev_h + 10.0f;
        }

        const auto draw_line = [&](const std::string& text, float em, Color c, gt3r::FontFace face = gt3r::FontFace::Body) {
            if (ry + em + 4.0f > area.bottom()) return;
            ui.label({rx, ry, rw, em + 4.0f}, text, em, c, 0.0f, face);
            ry += em + 5.0f;
        };

        draw_line(course_name(course_), 16.0f, palette.bright, gt3r::FontFace::Title);
        {
            const std::string layout_str = app.video().split_side_by_side
                ? tr("Side by side", "左右分屏", "左右分割", "左右分割")
                : tr("Top & bottom", "上下分屏", "上下分割", "上下分割");
            const std::string grid_str = ai_count_ == 0
                ? std::string(tr("1v1", "双人单挑", "雙人單挑", "1対1"))
                : std::string("2P + ") + std::to_string(ai_count_) + " AI";
            draw_line(tr_count(size_t(laps_), "lap", "laps", "圈", "圈", "周") + "  ·  " + layout_str + "  ·  " + grid_str, 13.0f, palette.ink);
        }

        ry += 4.0f;
        // Player 1 & Player 2 selected vehicles
        const auto draw_player_card = [&](int idx, const PickedCar& pc, bool mt) {
            const Color badge = idx == 0 ? Color{70, 175, 255, 255} : Color{255, 110, 90, 255};
            const std::string who = idx == 0 ? "1P  " : "2P  ";
            const std::string cname = cars_ ? cars_->name(pc.label) : pc.label;
            draw_line(who + cname + (mt ? "  [MT]" : "  [AT]"), 13.0f, badge, gt3r::FontFace::Title);
        };
        draw_player_card(0, car_[0], manual_[0]);
        draw_player_card(1, car_[1], manual_[1]);

        ry += 6.0f;
        // Live P1 / P2 controller status
        draw_line(tr("Controllers", "手柄状态", "手把狀態", "コントローラー"), 13.0f, palette.bright, gt3r::FontFace::Title);
#ifdef __SWITCH__
        const auto p1s = input::switch_pad_status(0);
        const auto p2s = input::switch_pad_status(1);
        draw_line(std::string("1P: ") + format_switch_pad(p1s), 12.0f, p1s.connected ? colors::kGood : colors::kBad);
        draw_line(std::string("2P: ") + format_switch_pad(p2s), 12.0f, p2s.connected ? colors::kGood : colors::kAccent);
        if (!p2s.connected) {
            for (const auto& l : Ui::wrap(tr("Connect a 2nd pad or tap Pair 2P Controllers (supports two detached single Joy-Cons).",
                                             "请连接第 2 个手柄，或点击左侧「双人手柄配对」（支持拆下单边双 Joy-Con 横握）。",
                                             "請連線第 2 支手把，或點選左側「雙人手把配對」（支援拆下單邊雙 Joy-Con 橫握）。",
                                             "2Pコントローラーを接続するか「2Pペアリング」（Joy-Con横持ち2本対応）を押してください。"),
                                          rw * Ui::kBodyEm / 11.5f)) {
                draw_line(l, 11.5f, palette.muted);
            }
        } else if (p1s.single_joycon || p2s.single_joycon) {
            for (const auto& l : Ui::wrap(tr("Single Joy-Con: Stick steer · Bottom Gas · Right Brake · Left Handbrake · Top View · SL/SR Shift",
                                             "单边 Joy-Con：摇杆转向 · 下键油门 · 右键刹车 · 左键手刹 · 上键视角 · SL/SR 换挡",
                                             "單邊 Joy-Con：搖桿轉向 · 下鍵油門 · 右鍵煞車 · 左鍵手煞 · 上鍵視角 · SL/SR 換檔",
                                             "横持ちJoy-Con：スティック操作 · 下:アクセル · 右:ブレーキ · 左:サイド · 上:視点 · SL/SR:シフト"),
                                          rw * Ui::kBodyEm / 11.5f)) {
                draw_line(l, 11.5f, palette.ink);
            }
        }
#else
        const std::string d0 = app.input().device_name(0);
        const std::string d1 = app.input().device_name(1);
        draw_line(std::string("1P: ") + d0, 12.0f, colors::kGood);
        draw_line(std::string("2P: ") + (d1 == "No device" ? std::string(tr("Keyboard (2P keys)", "键盘 2P 按键", "鍵盤 2P 按鍵", "キーボード 2Pキー")) : d1), 12.0f, colors::kText);
#endif

        rows_.render(ui, area, true, int(rows_.rows.size()) - 1, start_button, "{Start}");
        ui.footer(rows_.hint() + (!pad ? tr("   {Start} Start", "   {Start} 开始", "   {Start} 開始", "   {Start} 開始") : "") +
                  tr("   {Triangle} Back", "   {Triangle} 返回", "   {Triangle} 返回", "   {Triangle} 戻る"));
        rows_.overlay(ui);
    }

private:
    std::string course_name(const std::string& label) const {
        for (const auto& c : courses_)
            if (c.label == label) return c.name;
        return label;
    }

    void load_courses(App& app) {
        courses_.clear();
        std::set<std::string> seen;
        const bool prologue = app.db()->prologue();
        if (!prologue) {
            try {
                const menu::SaveEditor editor([v = app.vfs()](const std::string& p) { return v->read(p); }, menus_config(app, "arcade"));
                for (const menu::SaveEditor::Course& c : editor.courses()) {
                    if (c.photo || !seen.insert(c.label).second || !app.vfs()->exists("crs/" + c.label)) continue;
                    std::string name = c.name;
                    if (name.empty() || !can_show(name)) name = c.label;
                    courses_.push_back({c.label, name, 6});
                }
            } catch (const std::exception& e) {
                LOG_WARN("Split setup: SaveEditor courses failed (%s); falling back to SpecDb", e.what());
            }
        }
        // Always include SpecDb courses (covers GT4 Prologue and any unlisted disc tracks).
        for (const db::CourseEntry& c : app.db()->courses()) {
            if (!seen.insert(c.label).second || !app.vfs()->exists("crs/" + c.label)) continue;
            // Skip pure photo-travel backdrops if identifiable.
            if (c.label.rfind("photo_", 0) == 0) continue;
            std::string name = (!c.name.empty() && can_show(c.name)) ? c.name : c.label;
            courses_.push_back({c.label, name, 6});
        }
        // Include installed Mod courses.
        for (const db::SpecDb::ModCourse& m : app.db()->mod_courses()) {
            if (!m.id || !seen.insert(m.label).second || !app.vfs()->exists("crs/" + m.label)) continue;
            courses_.push_back({m.label, can_show(m.name) ? m.name : m.label, 6});
        }
        LOG_INFO("Split setup: %zu playable courses loaded", courses_.size());
    }

    bool car_playable(const std::string& label) const {
        if (!cars_ || !app_.db() || !app_.vfs()) return false;
        if (!cars_->find(label)) return false;
        for (const db::CarEntry& e : app_.db()->cars())
            if (e.label == label) return !e.model.empty() && app_.vfs()->exists("car/lod/" + e.model);
        return false;
    }

    std::string pick_default_car(const std::string& avoid = {}) const {
        if (!cars_) return {};
        for (const auto& c : cars_->cars()) {
            if (c.label == avoid) continue;
            if (car_playable(c.label)) return c.label;
        }
        return cars_->cars().empty() ? std::string() : cars_->cars().front().label;
    }

    void load_config(App& app) {
        const auto& cfg = app.config();
        course_ = cfg.get(kSection, "course").value_or("");
        if (course_.empty() || !app.vfs()->exists("crs/" + course_)) {
            course_ = app.vfs()->exists("crs/tsukuba") ? "tsukuba"
                    : !courses_.empty() ? courses_.front().label : "";
        }
        laps_ = std::clamp(std::atoi(cfg.get(kSection, "laps").value_or("3").c_str()), 1, 99);
        ai_count_ = std::clamp(std::atoi(cfg.get(kSection, "ai_count").value_or("0").c_str()), 0, kMaxAiOpponents);
        ai_level_ = std::clamp(std::atoi(cfg.get(kSection, "ai_level").value_or("0").c_str()), -10, 10);
        for (int i = 0; i < 2; ++i) {
            const std::string k = std::to_string(i + 1);
            car_[size_t(i)].label = cfg.get(kSection, "car" + k).value_or("");
            car_[size_t(i)].paint = std::max(0, std::atoi(cfg.get(kSection, "paint" + k).value_or("0").c_str()));
            manual_[size_t(i)] = cfg.get(kSection, "mt" + k).value_or("0") == "1";
            if (!car_playable(car_[size_t(i)].label)) {
                car_[size_t(i)].label = pick_default_car(i == 1 ? car_[0].label : "");
                car_[size_t(i)].paint = 0;
            }
        }
    }

    void save_config(App& app) {
        auto& cfg = app.config();
        cfg.set(kSection, "course", course_);
        cfg.set(kSection, "laps", std::to_string(laps_));
        cfg.set(kSection, "ai_count", std::to_string(ai_count_));
        cfg.set(kSection, "ai_level", std::to_string(ai_level_));
        for (int i = 0; i < 2; ++i) {
            const std::string k = std::to_string(i + 1);
            cfg.set(kSection, "car" + k, car_[size_t(i)].label);
            cfg.set(kSection, "paint" + k, std::to_string(car_[size_t(i)].paint));
            cfg.set(kSection, "mt" + k, manual_[size_t(i)] ? "1" : "0");
        }
        app.save_config();
    }

    void build_rows(App& app) {
        rows_.rows.clear();
        rows_.heading(tr("Race settings", "比赛设置", "比賽設定", "レース設定"));
        rows_.action(tr("Course", "赛道", "賽道", "コース"), course_name(course_), tr("Choose course", "选择赛道", "選擇賽道", "コース選択"), [this] {
            go_ = [this] {
                int sel = 0;
                for (size_t i = 0; i < courses_.size(); ++i)
                    if (courses_[i].label == course_) sel = int(i);
                picker_.open(courses_, sel, tr("2P Split-screen", "双人同屏对战", "雙人同屏對戰", "2P画面分割対戦"));
                picking_course_ = true;
            };
        });
        {
            std::vector<std::string> lap_opts;
            for (int n = 1; n <= 99; ++n) lap_opts.push_back(std::to_string(n));
            rows_.choice(tr("Laps", "圈数", "圈數", "周回数"), lap_opts, size_t(std::clamp(laps_, 1, 99) - 1), [this](size_t i) {
                laps_ = int(i) + 1;
                save_config(app_);
            });
        }
        {
            const auto v = app.video();
            rows_.choice(tr("Split layout", "分屏方式", "分割方式", "画面分割"),
                         {tr("Top and bottom", "上下分屏", "上下分割", "上下分割"), tr("Side by side", "左右分屏", "左右分割", "左右分割")},
                         v.split_side_by_side ? 1 : 0, [this](size_t i) {
                             auto nv = app_.video();
                             nv.split_side_by_side = (i == 1);
                             app_.set_video(nv);
                         });
            PageRow& perf = rows_.choice(tr("60 FPS split boost", "60 帧分屏优化", "60 幀分屏最佳化", "60FPS分割最適化"),
                                         {tr("Off (full visuals)", "关闭（原画质）", "關閉（原畫質）", "オフ（通常画質）"),
                                          tr("On (recommended)", "开启（推荐稳60帧）", "開啟（推薦穩60幀）", "オン（60FPS推奨）")},
                                         v.split_performance ? 1 : 0, [this](size_t i) {
                                             auto nv = app_.video();
                                             nv.split_performance = (i == 1);
                                             app_.set_video(nv);
                                         });
            if (v.split_performance) perf.tag = tr("no mirrors / lower 2P scale", "关后视镜/轻量特效", "關後視鏡/輕量特效", "ミラー停止/軽量化");
        }
        {
            std::vector<std::string> ai_opts{tr("None (1v1)", "无（双人单挑）", "無（雙人單挑）", "なし（1対1）")};
            for (int n = 1; n <= kMaxAiOpponents; ++n) ai_opts.push_back(std::to_string(n) + " AI");
            rows_.choice(tr("AI opponents", "AI 对手数量", "AI 對手數量", "AIライバル数"), ai_opts, size_t(ai_count_), [this](size_t i) {
                ai_count_ = int(i);
                save_config(app_);
            });
            if (ai_count_ > 0) {
                std::vector<std::string> lvl_opts;
                for (int d = -10; d <= 10; ++d) lvl_opts.push_back(d > 0 ? "+" + std::to_string(d) : std::to_string(d));
                rows_.choice(tr("AI difficulty", "AI 难度", "AI 難度", "AI難易度"), lvl_opts, size_t(ai_level_ + 10), [this](size_t i) {
                    ai_level_ = int(i) - 10;
                    save_config(app_);
                });
            }
        }

        // Player 1 & Player 2 vehicles
        for (int p = 0; p < 2; ++p) {
            rows_.heading(p == 0 ? tr("Player 1 (1P)", "玩家 1（1P）", "玩家 1（1P）", "プレイヤー1 (1P)")
                                 : tr("Player 2 (2P)", "玩家 2（2P）", "玩家 2（2P）", "プレイヤー2 (2P)"));
            const std::string cname = cars_ ? cars_->name(car_[size_t(p)].label) : car_[size_t(p)].label;
            rows_.action(p == 0 ? tr("1P Car", "1P 车辆", "1P 車輛", "1P 車種") : tr("2P Car", "2P 车辆", "2P 車輛", "2P 車種"),
                         cname, tr("Choose car", "更换车辆", "更換車輛", "車種選択"), [this, p] {
                             go_ = [this, p] { open_car_picker(p); };
                         });
            if (cars_) {
                const auto& paints = cars_->paints(car_[size_t(p)].label);
                if (!paints.empty()) {
                    std::vector<std::string> pnames;
                    for (const auto& pt : paints) pnames.push_back(pt.name);
                    const size_t cur = size_t(std::clamp(car_[size_t(p)].paint, 0, int(pnames.size()) - 1));
                    PageRow& prow = rows_.choice(tr("Color", "车漆颜色", "車漆顏色", "ボディカラー"), pnames, cur, [this, p](size_t i) {
                        car_[size_t(p)].paint = int(i);
                        save_config(app_);
                    });
                    const auto& rgb = paints[cur].rgb;
                    prow.swatch = {rgb[0], rgb[1], rgb[2], 255};
                }
            }
            rows_.choice(tr("Transmission", "变速箱", "變速箱", "トランスミッション"),
                         {tr("Automatic (AT)", "自动挡 (AT)", "自排 (AT)", "オートマ (AT)"),
                          tr("Manual (MT)", "手动挡 (MT)", "手排 (MT)", "マニュアル (MT)")},
                         manual_[size_t(p)] ? 1 : 0, [this, p](size_t i) {
                             manual_[size_t(p)] = (i == 1);
                             save_config(app_);
                         });
        }

        rows_.heading(tr("Controllers", "手柄与按键", "手把與按鍵", "コントローラー"));
#ifdef __SWITCH__
        rows_.action(tr("Pair 2P controllers", "双人手柄配对", "雙人手把配對", "2Pコントローラー接続"),
                     tr("Pro / Dual / Single Joy-Con", "含单边双 Joy-Con", "含單邊雙 Joy-Con", "Pro/横持ちJoy-Con"),
                     tr("Open Switch pairing", "打开系统配对", "開啟系統配對", "接続画面を開く"), [this] {
                         go_ = [this] {
                             input::switch_open_2p_controller_applet("1P", "2P");
                             SDL_UpdateJoysticks();
                         };
                     });
#endif
        const std::string p1_dev =
#ifdef __SWITCH__
            format_switch_pad(input::switch_pad_status(0));
#else
            app.input().device_name(0);
#endif
        const std::string p2_dev =
#ifdef __SWITCH__
            format_switch_pad(input::switch_pad_status(1));
#else
            app.input().device_name(1);
#endif
        rows_.action(tr("1P Controls", "1P 按键设置", "1P 按鍵設定", "1P 操作設定"), p1_dev,
                     tr("Configure", "调整按键", "調整按鍵", "設定する"), [this] {
                         go_ = [this] { app_.push(make_controls_screen(app_, 0)); };
                     });
        rows_.action(tr("2P Controls", "2P 按键设置", "2P 按鍵設定", "2P 操作設定"), p2_dev,
                     tr("Configure", "调整按键", "調整按鍵", "設定する"), [this] {
                         go_ = [this] { app_.push(make_controls_screen(app_, 1)); };
                     });

        // Final row: pinned Start button (matches QuickRaceScreen convention)
        rows_.action(tr("Start 2P race", "开始双人比赛", "開始雙人比賽", "2Pレース開始"), "",
                     tr("Start", "开始", "開始", "開始"), [this] {
                         go_ = [this] { start_race(app_); };
                     });
    }

    void open_car_picker(int player) {
        if (!cars_) return;
        CarPickerOptions opt;
        opt.title = player == 0 ? tr("Player 1 car", "选择 1P 车辆", "選擇 1P 車輛", "1P 車種選択")
                                : tr("Player 2 car", "选择 2P 车辆", "選擇 2P 車輛", "2P 車種選択");
        opt.now = car_[size_t(player)];
        opt.allowed = [this](const CarCatalog::Car& c) { return car_playable(c.label); };
        app_.push(make_car_picker(app_, cars_, std::move(opt), [this, player](const PickedCar& picked) {
            car_[size_t(player)] = picked;
            save_config(app_);
        }));
    }

    std::vector<std::pair<std::string, u32>> pick_ai_opponents() const {
        std::vector<std::pair<std::string, u32>> out;
        if (ai_count_ <= 0 || !cars_) return out;
        u64 avg_price = 0;
        int priced = 0;
        for (int i = 0; i < 2; ++i) {
            if (const auto* c = cars_->find(car_[size_t(i)].label); c && c->price > 0) avg_price += c->price, ++priced;
        }
        const double target = priced > 0 ? double(avg_price) / double(priced) : 30000.0;
        struct Cand {
            std::string label;
            double score;
        };
        std::vector<Cand> cands;
        for (const auto& c : cars_->cars()) {
            if (c.label == car_[0].label || c.label == car_[1].label) continue;
            if (!car_playable(c.label)) continue;
            const double p = c.price > 0 ? double(c.price) : target;
            const double ratio = std::fabs(std::log((p + 1000.0) / (target + 1000.0)));
            cands.push_back({c.label, ratio});
        }
        std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.score < b.score; });
        const size_t pool = std::min<size_t>(cands.size(), size_t(std::max(ai_count_ * 3, 12)));
        for (size_t i = 0; i < pool && int(out.size()) < ai_count_; ++i) {
            const size_t pick = (i * 3 + size_t(laps_)) % pool;
            const std::string& lbl = cands[pick].label;
            if (std::any_of(out.begin(), out.end(), [&](const auto& x) { return x.first == lbl; })) continue;
            out.emplace_back(lbl, 0u);
        }
        for (const auto& c : cands) {
            if (int(out.size()) >= ai_count_) break;
            if (std::any_of(out.begin(), out.end(), [&](const auto& x) { return x.first == c.label; })) continue;
            out.emplace_back(c.label, 0u);
        }
        return out;
    }

    void start_race(App& app) {
        if (course_.empty() || !app.vfs()->exists("crs/" + course_)) {
            error_ = tr("Please choose a valid course.", "请先选择有效赛道。", "請先選擇有效賽道。", "有効なコースを選択してください。");
            return;
        }
        if (!car_playable(car_[0].label) || !car_playable(car_[1].label)) {
            error_ = tr("Please choose valid cars for 1P and 2P.", "请为 1P 和 2P 选择有效车辆。", "請為 1P 與 2P 選擇有效車輛。", "1P・2Pの有効な車種を選択してください。");
            return;
        }
        save_config(app);
        SplitRaceConfig cfg;
        cfg.course = course_;
        cfg.laps = laps_;
        cfg.ai_level = ai_level_;
        cfg.side_by_side = app.video().split_side_by_side;
        cfg.split_performance = app.video().split_performance;
        cfg.cars = {car_[0].label, car_[1].label};
        cfg.paints = {u32(std::max(0, car_[0].paint)), u32(std::max(0, car_[1].paint))};
        cfg.manual = manual_;
        cfg.ai_cars = pick_ai_opponents();
        error_.clear();
        LOG_INFO("Split setup: launching 2P on %s (%d laps, layout=%s, perf=%d, ai=%zu, 1P=%s, 2P=%s)",
                 cfg.course.c_str(), cfg.laps, cfg.side_by_side ? "side" : "stacked", int(cfg.split_performance),
                 cfg.ai_cars.size(), cfg.cars[0].c_str(), cfg.cars[1].c_str());
        app.push(make_split_screen(app, cfg));
    }

    App& app_;
    std::shared_ptr<CarCatalog> cars_;
    std::vector<gt3r::PickerCourse> courses_;
    CoursePicker picker_{app_};
    bool picking_course_ = false;
    PageRows rows_;
    std::function<void()> go_;
    std::string course_;
    int laps_ = 3, ai_count_ = 0, ai_level_ = 0;
    std::array<PickedCar, 2> car_;
    std::array<bool, 2> manual_{false, false};
    std::string error_;
};

} // namespace

std::unique_ptr<Screen> make_split_setup_screen(App& app) { return std::make_unique<SplitSetupScreen>(app); }

} // namespace gt4r
