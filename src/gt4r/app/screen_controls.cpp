// A player's controls: the device, how the race reads it, its motors, triggers and force feedback, the game's own steering and
// vibration options, what each race control and each menu button is bound to, and the songs' controls. The game's Options pages
// for these (the button configurations, Vibration, Steering) show only a way here; what they set is shown and set here, in the
// game's own options (app/game_options.h). Ours are kept in config.ini.

#include "gt4r/app/app.h"
#include "gt4r/app/game_options.h"
#include "gt4r/app/page.h"
#include "gt4r/app/ui_lang.h"
#include "gt4r/input/player_controls.h"
#include "platform/render_scale.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>

namespace gt4r {

namespace {

using gt3r::PadTarget;

std::string percent(float v) { return std::to_string(int(std::lround(v * 100))) + "%"; }

#ifdef __SWITCH__
std::string switch_pad_label(int player) {
    const auto st = input::switch_pad_status(player);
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

class ControlsScreen : public Screen {
public:
    ControlsScreen(App& app, int player, bool to_game, ControlsSection section, std::shared_ptr<GameOptions> options)
        : player_(player), to_game_(to_game), options_(options ? std::move(options) : saved_game_options(app)),
          wheel_(input::WheelSettings::load(app.config())) {
        first_row_ = section == ControlsSection::Wheel    ? tr("Wheel driven as", "方向盘模拟类型", "方向盤模擬類型", "ハンドル種別")
                   : section == ControlsSection::Rumble   ? tr("Rumble", "震动模式", "震動模式", "振動モード")
                   : section == ControlsSection::Steering ? tr("Active steering", "主动转向辅助", "主動轉向輔助", "アクティブステアリング")
                                                          : "";
    }

    // (a wrong choice of device can be taken back with any other)
    bool landscape_ui() const override { return true; }
    bool menu_input_any_device() const override { return true; }

    void update(App& app, double dt) override {
        gt3r::InputManager& in = app.input();
        if (note_left_ > 0 && (note_left_ -= dt) <= 0) note_.clear();
        if (test_left_ > 0) { // the motors' test
            test_left_ -= dt;
            in.set_rumble(player_, test_left_ > 0 ? gt3r::PadRumble{160, 160} : gt3r::PadRumble{});
        }
        if (capturing_) {
            capture(app, dt);
            build(app);
            return;
        }
        const MenuInput& m = app.menu();
        if (confirm_.open()) return confirm_.update(app);
        build(app);
        if (rows_.choosing()) {
            if (rows_.update(app).changed) changed_ = true;
            return build(app);
        }
        meters_.tick(dt);
        for (const auto& a : app.pointer()) meters_.input(a);
        // Opened from one of the game's pages: its part selected.
        if (const std::string first = std::exchange(first_row_, std::string()); !first.empty())
            for (size_t i = 0; i < rows_.rows.size(); ++i)
                if (rows_.rows[i].label == first) {
                    rows_.selected = int(i);
                    break;
                }
        if (m.pressed(PadButton::Triangle)) {
            if (changed_) save(app);
            if (const std::string error = options_->close(); !error.empty()) {
                message_ = std::string(tr("Your saved game could not be changed: ", "无法写入游戏存档：", "無法寫入遊戲存檔：", "セーブデータを更新できませんでした：")) + error;
                return;
            }
            in.set_rumble(player_, {});
            app.pop();
            return;
        }
        if (m.pressed(PadButton::Select) && selected_binding()) clear_selected(in);
        else if (rows_.update(app).changed) changed_ = true;
        build(app);
    }

    // Delete clears the highlighted binding, as Select does (no menu button is the Delete key).
    // Escape can arrive before InputManager starts capture. Android Back
    // is handled by the app, or by the menu while waiting for release.
    void on_event(App& app, const SDL_Event& e) override {
        if (releasing_ && e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE) return end_capture(app);
        if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_DELETE && !e.key.repeat && !capturing_ && !confirm_.open() && !rows_.choosing() && selected_binding())
            clear_selected(app.input());
    }

    void render(App& app, Ui& ui) override {
        gt3r::InputManager& in = app.input();
        const std::string title =
            ui_lang() == UiLang::ZhCn ? "玩家 " + std::to_string(player_ + 1) + " 按键控制"
          : ui_lang() == UiLang::ZhTw ? "玩家 " + std::to_string(player_ + 1) + " 按鍵控制"
          : ui_lang() == UiLang::Ja   ? "プレイヤー" + std::to_string(player_ + 1) + " コントローラー"
                                      : "Player " + std::to_string(player_ + 1) + " controls";
        const std::string sub =
#ifdef __SWITCH__
            switch_pad_label(player_);
#else
            in.device_name(player_);
#endif
        page_header(app, ui, title, sub,
                    to_game_ ? tr("Back to game", "返回游戏", "返回遊戲", "ゲームへ戻る")
                             : tr("Back", "返回", "返回", "戻る"));
        const auto& p = ui.palette();
        auto area = gt3r::menu_body(ui);
        const float width = std::clamp(area.w * 0.30f, 152.0f, 280.0f);
        const gt3r::UiRect side{area.right() - width, area.y, width, area.h};
        area.w -= width;
        rows_.render(ui, area);
        {
            gt3r::MenuClip clip(ui, side);
            // What the race would be given now.
            const input::RaceInput now = input::read_player(in, player_, wheel_);
            const sim::rules::PadFrame& f = now.frame;
            const float x = side.x + 14, w = side.w - 28;
            const float top = side.y + 8 - meters_.offset();
            ui.label({x, top, w, 25}, tr("Live input", "实时输入测试", "即時輸入測試", "リアルタイム入力"), 18, p.bright, 0, gt3r::FontFace::Title);
            const auto bar = [&](float y, const char* name, float v, bool center) {
                y = top + (y - 50) * 1.16f + 32;
                ui.label({x, y, w, 16}, name, 15, p.ink);
                ui.fill(x, y + 19, w, 5, p.panel);
                if (center) ui.fill(x + w / 2 + std::min(0.0f, v) * w / 2, y + 19, std::fabs(v) * w / 2, 5, p.bright);
                else ui.fill(x, y + 19, v * w, 5, p.bright);
            };
            const auto pedal = [](bool analog, int v) { return analog ? float(v) / 4096.0f : v ? 1.0f : 0.0f; };
            const float steer = f.flags & 1 ? -float(f.steer) / 4096.0f : f.steer > 0 ? -1.0f : f.steer < 0 ? 1.0f : 0.0f;
            bar(50, tr("Steering", "转向", "轉向", "ステアリング"), steer, true);
            bar(76, tr("Accelerator", "油门", "油門", "アクセル"), pedal(f.flags & 2, f.throttle), false);
            bar(102, tr("Brake", "刹车", "煞車", "ブレーキ"), pedal(f.flags & 4, f.brake), false);
            bar(128, tr("Reverse", "倒车", "倒車", "リバース"), pedal(f.flags & 8, f.back), false);
            // A clutch pedal's bar only while one is bound; the lines below move down to make room.
            const float below = now.has_clutch ? 26 : 0;
            if (now.has_clutch) bar(154, tr("Clutch", "离合器", "離合器", "クラッチ"), float(f.clutch) / 255.0f, false);
            std::string more = std::string(tr("Steered by ", "转向方式：", "轉向方式：", "操舵：")) +
                               (f.kind == 6 ? tr("a wheel, 900 degrees", "900度方向盘", "900度方向盤", "900度ハンドル")
                              : f.kind == 4 ? tr("a wheel, 200 degrees", "200度方向盘", "200度方向盤", "200度ハンドル")
                              : f.kind == 2 ? tr("a stick", "摇杆", "搖桿", "スティック")
                                            : tr("buttons", "方向键", "方向鍵", "ボタン"));
            if (f.shift) more += f.shift > 0 ? tr(", shift up", "，升档", "，升檔", "・シフトアップ") : tr(", shift down", "，降档", "，降檔", "・シフトダウン");
            if (f.third) more += tr(", handbrake", "，手刹", "，手煞車", "・サイドブレーキ");
            if (f.nitrous) more += tr(", nitrous", "，氮气加速", "，氮氣加速", "・ナイトロ");
            if (now.views & input::RaceInput::kPlayView) more += tr(", change view", "，切换视角", "，切換視角", "・視点切替");
            if (now.views & (input::RaceInput::kBackView | input::RaceInput::kRearView)) more += tr(", look back", "，向后看", "，向後看", "・後方確認");
            float y = top + 158 + below * 1.16f;
            const auto detail = [&](const std::string& text, Color c) {
                for (const auto& line : Ui::wrap(text, w * Ui::kBodyEm / 14)) {
                    ui.label({x, y, w, 17}, line, 14, c);
                    y += 17;
                }
                y += 6;
            };
            detail(more, p.ink);
            if (!in.wheel_steering(player_) && in.race_uses_menu_pad(player_))
                detail(tr("Editing an original GT4 binding creates a custom race layout.",
                          "修改 GT4 原版键位将自动创建自定义比赛键位方案。",
                          "修改 GT4 原版鍵位將自動建立自訂比賽鍵位方案。",
                          "GT4オリジナル配置を変更するとカスタムレース配置が作成されます。"), p.muted);
            for (const std::string* text : {&message_, &note_})
                if (!text->empty()) detail(*text, Color{255,160,147});
            meters_.layout(side, y - top + 12, 24);
            meters_.draw(ui);
        }
        std::string hint = rows_.hint();
        if (selected_binding()) hint += tr("  {Select|Delete} Clear", "  {Select|Delete} 清除", "  {Select|Delete} 清除", "  {Select|Delete} 消去");
        ui.footer(hint + (to_game_ ? tr("   {Triangle} Return to game", "   {Triangle} 返回游戏", "   {Triangle} 返回遊戲", "   {Triangle} ゲームへ戻る")
                                   : tr("   {Triangle} Back", "   {Triangle} 返回", "   {Triangle} 返回", "   {Triangle} 戻る")));
        rows_.overlay(ui);
        if (capturing_) {
            std::string held;
            if (!releasing_ && chord_ >= 0)
                for (const gt3r::InputSource& s : in.chord_so_far()) held += (held.empty() ? "" : " + ") + in.describe(player_, s);
            const auto safe = ui.safe();
            const float w = std::min(safe.w - 24, 400.0f), x = safe.x + (safe.w - w) / 2, y = safe.y + (safe.h - 148) / 2;
            ui.fill(0, 0, ui.width(), ui.height(), Color{0,0,0,170});
            ui.fill(x, y, w, 148, p.panel);
            ui.label({x + 16, y + 6, w - 32, 34}, target_.label, 20, p.bright, 0, gt3r::FontFace::Title);
            const auto remaining = std::to_string(int(std::ceil(std::max(0.0, capture_left_))));
            ui.label({x + 16, y + 40, w - 32, 24},
                     releasing_ ? std::string(tr("Release all buttons, keys and pedals", "请松开所有按键与踏板", "請放開所有按鍵與踏板", "すべてのボタン・キー・ペダルを離してください"))
                                : std::string(tr("Press a control  (", "请按下要绑定的按键（", "請按下要綁定的按鍵（", "割り当てる操作を入力（")) + remaining + tr(" s)", " 秒）", " 秒）", " 秒）"),
                     16, p.ink);
            ui.label({x + 16, y + 65, w - 32, 20}, held, 15, p.bright);
            gt3r::menu_button(ui, {x + 12, y + 91, w - 24, 48},
                              ui.touch() ? tr("Cancel", "取消", "取消", "キャンセル") : tr("{Triangle} Cancel", "{Triangle} 取消", "{Triangle} 取消", "{Triangle} キャンセル"));
        }
        if (confirm_.open()) confirm_.render(ui);
    }

private:
    struct Binding {
        std::string label;
        PadTarget target;
        bool menu = false;  // the menus' binding, not the race's
        int action = -1;    // a song's control
        bool halves = false; // a whole axis that also lists its halves' inputs (-, +)
    };

    // First waits for every input to be let go, so the press that chose the row is not what it binds (at most 1.5 s: a
    // stick resting off center does not hold it up). Then waits for the input; Esc, Back (InputManager), a tap or a click
    // (a phone has nothing else to press), or 6 s without one leave the binding as it is.
    void capture(App& app, double dt) {
        gt3r::InputManager& in = app.input();
        capture_left_ -= dt;
        const auto& pointer = app.pointer();
        const bool cancel = std::any_of(pointer.begin(), pointer.end(), [](const gt3r::PointerInput::Action& a) {
            return a.kind == gt3r::PointerInput::Action::Kind::Click || a.kind == gt3r::PointerInput::Action::Kind::Back;
        });
        if (releasing_) {
            const auto at_rest = [](const gt3r::PadState& s) {
                bool rest = s.buttons == 0;
                for (u8 v : s.axes) rest &= std::abs(int(v) - 128) < 40;
                return rest;
            };
            if (cancel || app.menu().pressed(PadButton::Triangle)) return end_capture(app);
            if ((at_rest(in.any_device_pad()) && at_rest(in.pad(player_))) || capture_left_ <= 0) {
                releasing_ = false, capture_left_ = 6.0;
                if (chord_ >= 0) in.begin_chord_capture(player_);
                else in.begin_capture(player_);
            }
            return;
        }
        if (cancel || (capture_left_ <= 0 && in.chord_so_far().empty())) in.cancel_capture();
        if (chord_ >= 0) {
            if (const auto got = in.poll_chord()) {
                in.bind_action(player_, gt3r::PadAction(chord_), *got, replace_);
                changed_ = true;
            } else if (in.capturing()) return;
        } else if (const auto got = in.poll_capture()) {
            const bool bound = target_.menu ? in.bind(player_, target_.target, got->source, replace_, got->rest)
                                            : in.bind_race(player_, target_.target, got->source, replace_, got->rest);
            if (bound) changed_ = true;
            else { // a button or key on a whole axis
                const gt3r::PadAxis axis = target_.target.axis;
                note_ = target_.menu                ? tr("A button or key can't move a stick both ways: use the direction buttons' rows.",
                                                         "单个按键无法绑定整条摇杆轴，请绑定到对应的方向键行。",
                                                         "單個按鍵無法綁定整條搖桿軸，請綁定到對應的方向鍵行。",
                                                         "単一ボタンは軸全体に割り当てできません。方向キー行を使用してください。")
                        : axis == gt3r::PadAxis::RX ? tr("A button or key can't look both ways: bind it to Look left or Look right.",
                                                         "单个按键无法同时绑定左右环视，请分别绑定到「向左看」或「向右看」。",
                                                         "單個按鍵無法同時綁定左右環視，請分別綁定到「向左看」或「向右看」。",
                                                         "単一ボタンは左右両方に割り当てできません。「左を見る」「右を見る」を使ってください。")
                        : axis == gt3r::PadAxis::RY ? tr("A button or key can't look both ways: bind it to Look back.",
                                                         "单个按键无法绑定前后环视，请绑定到「向后看」。",
                                                         "單個按鍵無法綁定前後環視，請綁定到「向後看」。",
                                                         "単一ボタンは前後両方に割り当てできません。「後方確認」を使ってください。")
                                                    : tr("A button or key can't steer both ways: bind it to Steer left or Steer right.",
                                                         "单个按键无法同时左右转向，请分别绑定到「向左转」或「向右转」。",
                                                         "單個按鍵無法同時左右轉向，請分別綁定到「向左轉」或「向右轉」。",
                                                         "単一ボタンは左右操舵に割り当てできません。「左へ曲がる」「右へ曲がる」を使ってください。");
                note_left_ = 4;
            }
        } else if (in.capturing()) return;
        end_capture(app);
    }

    void end_capture(App& app) {
        app.input().cancel_capture();
        capturing_ = releasing_ = false, chord_ = -1;
        app.menu().suppress(); // the captured (or cancelling) press is not also a menu press
    }

    void begin(gt3r::InputManager& in, const Binding& b, bool replace) {
        guard_edit(in, b, [this, b, replace] { target_ = b, replace_ = replace, capturing_ = releasing_ = true, chord_ = b.action, capture_left_ = 1.5; });
    }

    // The highlighted row's binding, if it is one.
    const Binding* selected_binding() const {
        return rows_.selected >= 0 && rows_.selected < int(bound_.size()) && bound_[size_t(rows_.selected)] ? &*bound_[size_t(rows_.selected)] : nullptr;
    }
    void clear_selected(gt3r::InputManager& in) {
        const Binding b = *selected_binding();
        guard_edit(in, b, [this, &in, b] { clear(in, b), changed_ = true; });
    }

    // An edit while a layout is chosen makes new custom bindings from it plus the edit. When custom ones are kept, that
    // replaces them: asked first, Cancel selected.
    void guard_edit(gt3r::InputManager& in, const Binding& b, std::function<void()> edit) {
        const bool race = !b.menu;
        if (b.action >= 0 || (race ? in.is_race_custom(player_) : in.is_custom(player_)) || !in.has_custom(player_, race)) return edit();
        const char* kind_name = in.kind(player_) == gt3r::DeviceKind::Pad   ? tr("the controller layout", "默认手柄方案", "預設手把方案", "コントローラー配置")
                              : in.kind(player_) == gt3r::DeviceKind::Wheel ? tr("the wheel layout", "默认方向盘方案", "預設方向盤方案", "ハンドル配置")
                              : in.kind(player_) == gt3r::DeviceKind::Keyboard ? tr("the keyboard layout", "默认键盘方案", "預設鍵盤方案", "キーボード配置")
                                                                               : tr("no buttons", "空方案", "空方案", "割り当てなし");
        const std::string text = race
            ? std::string(tr("Replace your custom race controls with ", "是否用「", "是否用「", "カスタムレース操作を「")) +
              (in.race_layout(player_) == "gt3" ? tr("Gran Turismo 4 original", "GT4 原版键位", "GT4 原版鍵位", "GT4オリジナル") : tr("Modern", "现代键位", "現代鍵位", "モダン")) +
              tr(" plus this change?", "」加本次修改覆盖当前自定义比赛键位？", "」加本次修改覆蓋目前自訂比賽鍵位？", "」+この変更で上書きしますか？")
            : std::string(tr("Replace your custom menu buttons with ", "是否用「", "是否用「", "カスタムメニュー操作を「")) + kind_name +
              tr(" plus this change?", "」加本次修改覆盖当前自定义菜单按键？", "」加本次修改覆蓋目前自訂選單按鍵？", "」+この変更で上書きしますか？");
        confirm_.ask(tr("Replace bindings?", "覆盖按键配置？", "覆蓋按鍵設定？", "割り当てを上書きしますか？"), {text},
                     tr("Replace", "覆盖", "覆蓋", "上書き"), tr("Cancel", "取消", "取消", "キャンセル"), [this, edit] { edit(), changed_ = true; });
    }

    void clear(gt3r::InputManager& in, const Binding& b) {
        for (const gt3r::BindingSet s : {gt3r::BindingSet::Controller, gt3r::BindingSet::Keyboard}) {
            if (b.action >= 0) in.clear_action(player_, gt3r::PadAction(b.action), s);
            else if (b.menu) in.clear_target(player_, b.target, s);
            else in.clear_race_target(player_, b.target, s);
        }
    }

    void build(App& app) {
        gt3r::InputManager& in = app.input();
        const int p = player_;
        rows_.rows.clear();
        bound_.clear();
        if (!to_game_) {
            rows_.pick(tr("Player", "配置玩家", "設定玩家", "プレイヤー"),
                       {{"0", tr("Player 1 (1P)", "玩家 1（1P）", "玩家 1（1P）", "プレイヤー1 (1P)")},
                        {"1", tr("Player 2 (2P)", "玩家 2（2P）", "玩家 2（2P）", "プレイヤー2 (2P)")}},
                       std::to_string(p), [this, &app](const std::string& v) {
                           const int next = v == "1" ? 1 : 0;
                           if (next == player_) return;
                           if (changed_) {
                               save(app);
                               changed_ = false;
                           }
                           app.input().set_rumble(player_, {});
                           test_left_ = 0;
                           player_ = next;
                       });
#ifdef __SWITCH__
            rows_.action(tr("Pair 2P controllers", "双人手柄配对", "雙人手把配對", "2Pコントローラー接続"),
                         tr("Pro / Dual / Single Joy-Con", "含单边双 Joy-Con", "含單邊雙 Joy-Con", "Pro/横持ちJoy-Con"),
                         tr("Open Switch pairing", "打开系统配对", "開啟系統配對", "接続画面を開く"), [] {
                             input::switch_open_2p_controller_applet("1P", "2P");
                             SDL_UpdateJoysticks();
                         });
#endif
        }
        std::vector<std::pair<std::string, std::string>> devices{{"auto", tr("Automatic", "自动识别", "自動辨識", "自動")}};
        for (const std::string& n : in.device_names())
            if (std::none_of(devices.begin(), devices.end(), [&](const auto& d) { return d.first == n; })) devices.emplace_back(n, n);
        if (in.device_filter(p) != "auto" && !in.keyboard_only(p) && std::none_of(devices.begin(), devices.end(), [&](const auto& d) { return d.first == in.device_filter(p); }))
            devices.emplace_back(in.device_filter(p), in.device_filter(p) + tr(" (not connected)", "（未连接）", "（未連線）", "（未接続）"));
        devices.emplace_back(gt3r::InputManager::kKeyboardOnly, tr("Keyboard only", "仅键盘", "僅鍵盤", "キーボードのみ"));
        rows_.pick(tr("Controller", "控制设备", "控制裝置", "コントローラー"), devices, in.device_filter(p), [&in, p](const std::string& v) { in.set_device_filter(p, v); });
        const bool wheel = in.wheel_steering(p);
        if (!wheel) {
            std::vector<std::pair<std::string, std::string>> layouts{{"modern", tr("Modern", "现代键位", "現代鍵位", "モダン")}, {"gt3", tr("Gran Turismo 4 original", "GT4 原版键位", "GT4 原版鍵位", "GT4オリジナル")}};
            const bool custom = in.is_race_custom(p);
            if (custom || in.has_custom(p, true)) layouts.emplace_back("custom", tr("Custom", "自定义", "自訂", "カスタム"));
            rows_.pick(tr("Race controls", "比赛键位方案", "比賽鍵位方案", "レース操作タイプ"), layouts, custom ? "custom" : in.race_layout(p), [&in, p](const std::string& v) {
                if (v == "custom") in.use_custom(p, true);
                else in.set_race_layout(p, v);
            });
        }
        rows_.slider(tr("Steering dead zone", "转向死区", "轉向死區", "ステアリングデッドゾーン"), in.steering_deadzone(p), 0, gt3r::InputManager::kSteeringDeadzoneMax, 0.01f, percent, [&in, p](float v) { in.set_steering_deadzone(p, v); });
        rows_.slider(tr("Steering response", "转向线性曲线", "轉向線性曲線", "ステアリング応答"), in.steering_curve(p), gt3r::InputManager::kSteeringCurveMin, gt3r::InputManager::kSteeringCurveMax, 0.05f,
                     [](float v) {
                         char b[64];
                         const char* fmt = v > 1.001f ? tr("%.2f, finer near the center", "%.2f（中心更细腻）", "%.2f（中心更細膩）", "%.2f（中央付近を繊細に）")
                                         : v < 0.999f ? tr("%.2f, quicker off the center", "%.2f（转向更灵敏）", "%.2f（轉向更靈敏）", "%.2f（反応を鋭く）")
                                                      : tr("%.2f, as you steer", "%.2f（线性）", "%.2f（線性）", "%.2f（リニア）");
                         std::snprintf(b, sizeof b, fmt, double(v));
                         return std::string(b);
                     },
                     [&in, p](float v) { in.set_steering_curve(p, v); });
#if !GT3R_XR
        // Mouse steering (ours, the engine's as GT3 Revisited has it; computers): the arrow's place across the window steers like
        // a wheel, its middle straight ahead; with the pedals, the left button accelerates and the right one brakes. It adds to
        // the race controls in use.
        if (!gt3r::platform::is_mobile()) {
            using MS = gt3r::InputManager::MouseSteering;
            const MS ms = in.mouse_steering(p);
            rows_.pick(tr("Mouse steering", "鼠标转向", "滑鼠轉向", "マウスステアリング"),
                       {{"off", tr("Off", "关闭", "關閉", "オフ")},
                        {"steer", tr("Steer", "仅转向", "僅轉向", "ステアのみ")},
                        {"pedals", tr("Steer, left button gas, right button brake", "转向（左键油门 / 右键刹车）", "轉向（左鍵油門 / 右鍵煞車）", "ステア（左アクセル・右ブレーキ）")}},
                       ms == MS::Pedals ? "pedals" : ms == MS::Steer ? "steer" : "off",
                       [&in, p](const std::string& v) { in.set_mouse_steering(p, v == "pedals" ? MS::Pedals : v == "steer" ? MS::Steer : MS::Off); });
            if (ms != MS::Off)
                rows_.slider(tr("Mouse steering width, lock to lock", "鼠标满舵行程宽度", "滑鼠滿舵行程寬度", "マウス操舵幅（ロック・トゥ・ロック）"),
                             in.mouse_steering_width(p), gt3r::InputManager::kMouseWidthMin, gt3r::InputManager::kMouseWidthMax, 0.05f,
                             [](float v) { return percent(v) + tr(" of the window", " 窗口宽度", " 視窗寬度", "（ウィンドウ幅）"); },
                             [&in, p](float v) { in.set_mouse_steering_width(p, v); });
        }
#endif
        gt3r::ForceFeedbackConfig ffb = in.ffb_config();
        const auto set_ffb = [&in, ffb](auto&& change) {
            gt3r::ForceFeedbackConfig c = ffb;
            change(c);
            in.set_ffb_config(c);
        };
        if (wheel) {
            rows_.pick(tr("Wheel driven as", "方向盘模拟类型", "方向盤模擬類型", "ハンドル種別"), {{"3", tr("Driving Force Pro (900 degrees)", "Driving Force Pro（900度）", "Driving Force Pro（900度）", "GT Force Pro（900度）")}, {"2", tr("Driving Force (200 degrees)", "Driving Force（200度）", "Driving Force（200度）", "GT Force（200度）")}}, std::to_string(int(wheel_.wheel)),
                       [this](const std::string& v) { wheel_.wheel = u8(std::atoi(v.c_str())); });
            rows_.slider(tr("Wheel's rotation, as its driver has it", "方向盘物理转角", "方向盤物理轉角", "ハンドル回転角"), wheel_.rotation, 180, 1440, 30, [](float v) { return std::to_string(int(v)) + tr(" degrees", " 度", " 度", "度"); }, [this](float v) { wheel_.rotation = v; });
            // One setting with the game's own ("WHEEL FEEDBACK", per player): the force is sent when both are on.
            GameOptions* o = options_->state() ? options_.get() : nullptr;
            const bool forces = ffb.wheel && (!o || o->wheel_feedback(p));
            rows_.pick(tr("Force feedback", "力反馈", "力回饋", "フォースフィードバック"), {{"off", tr("None", "关闭", "關閉", "オフ")}, {"on", tr("From the road", "开启（路面反馈）", "開啟（路面回饋）", "オン（路面連動）")}}, forces ? "on" : "off", [set_ffb, o, p](const std::string& v) {
                const bool on = v == "on";
                if (o) o->set_wheel_feedback(p, on);
                if (on || !o) set_ffb([&](auto& c) { c.wheel = on; }); // (ours stays on while the game's is per player)
            });
            rows_.pick(tr("Force model", "力反馈模型", "力回饋模型", "フォースモデル"), {{"auto", tr("Automatic (Modern)", "自动（现代）", "自動（現代）", "自動（モダン）")}, {"modern", tr("Modern", "现代", "現代", "モダン")}, {"gt3", tr("Gran Turismo 4 original", "GT4 原版", "GT4 原版", "GT4オリジナル")}}, ffb.wheel_mode,
                       [set_ffb](const std::string& v) { set_ffb([&](auto& c) { c.wheel_mode = v; }); });
            rows_.slider(tr("Strength", "总力度", "總力度", "全体の強さ"), ffb.strength, 0, 2, 0.05f, percent, [set_ffb](float v) { set_ffb([&](auto& c) { c.strength = v; }); });
            rows_.slider(tr("Steering force", "转向阻力", "轉向阻力", "ステアリング反力"), ffb.steering, 0, 1, 0.05f, percent, [set_ffb](float v) { set_ffb([&](auto& c) { c.steering = v; }); });
            rows_.slider(tr("Centering spring", "回正力度", "回正力度", "センタリングスプリング"), ffb.spring, 0, 1, 0.05f, percent, [set_ffb](float v) { set_ffb([&](auto& c) { c.spring = v; }); });
            if (!ffb.gt3_wheel()) rows_.slider(tr("Lighter in understeer by", "推头减力幅度", "推頭減力幅度", "アンダーステア軽減"), ffb.understeer, 0, 1, 0.05f, percent, [set_ffb](float v) { set_ffb([&](auto& c) { c.understeer = v; }); });
            rows_.pick(tr("Force's direction", "力反馈方向", "力回饋方向", "フォース方向"), {{"off", tr("As the wheel gives it", "默认", "預設", "通常")}, {"on", tr("The other way", "反向", "反向", "反転")}}, ffb.invert ? "on" : "off",
                       [set_ffb](const std::string& v) { set_ffb([&](auto& c) { c.invert = v == "on"; }); });
        }
        {
            // Off is the game's own vibration option (the DualShock 2's "ON", per player), which the race honors whatever the kind.
            GameOptions* o = options_->state() ? options_.get() : nullptr;
            std::vector<std::pair<std::string, std::string>> kinds{{"auto", tr("Automatic (Modern)", "自动（3D HD 现代）", "自動（3D HD 現代）", "自動（モダン）")}, {"modern", tr("Modern", "现代 3D 震动", "現代 3D 震動", "モダン")}, {"gt3", tr("Gran Turismo 4 original", "GT4 原版震动", "GT4 原版震動", "GT4オリジナル")}};
            if (o) kinds.insert(kinds.begin(), {"off", tr("Off", "关闭", "關閉", "オフ")});
            rows_.pick(tr("Rumble", "震动模式", "震動模式", "振動モード"), kinds, o && !o->vibration(p) ? "off" : in.rumble_mode(p), [&in, p, o](const std::string& v) {
                if (o) o->set_vibration(p, v != "off");
                if (v != "off") in.set_rumble_mode(p, v);
            });
            rows_.slider(tr("Rumble strength", "震动强度", "震動強度", "振動の強さ"), in.rumble_strength(p), 0, gt3r::InputManager::kRumbleStrengthMax, 0.05f, percent,
                         [&in, p](float v) { in.set_rumble_strength(p, v); });
        }
        if (!wheel) {
            rows_.pick(tr("Triggers", "自适应扳机", "自適應扳機", "アダプティブトリガー"), {{"off", tr("Free", "关闭", "關閉", "オフ")}, {"on", tr("Brake resistance, the edge of grip", "开启（刹车阻尼/抓地力）", "開啟（煞車阻尼/抓地力）", "オン（ブレーキ抵抗）")}}, ffb.triggers ? "on" : "off",
                       [set_ffb](const std::string& v) { set_ffb([&](auto& c) { c.triggers = v == "on"; }); });
            if (ffb.triggers) {
                rows_.slider(tr("Brake trigger's resistance", "刹车扳机阻尼", "煞車扳機阻尼", "ブレーキトリガー抵抗"), ffb.trigger_force, 0, 1, 0.05f, percent, [set_ffb](float v) { set_ffb([&](auto& c) { c.trigger_force = v; }); });
                rows_.slider(tr("Throttle trigger's buzz", "油门扳机震动", "油門扳機震動", "アクセル振動"), ffb.throttle_buzz, 0, 1, 0.05f, percent, [set_ffb](float v) { set_ffb([&](auto& c) { c.throttle_buzz = v; }); });
            }
            rows_.action(tr("Try the motors", "测试手柄震动", "測試手把震動", "振動テスト"), tr("half a second", "震动 0.5 秒", "震動 0.5 秒", "0.5秒テスト"), tr("try", "测试", "測試", "テスト"), [this] { test_left_ = 0.5; });
            const Binding steer = axis("", gt3r::InputSource::Half::Full);
            const bool tilts = tilt_bound(in, steer.target);
            if (in.kind(p) == gt3r::DeviceKind::Pad)
                rows_.pick(tr("Tilting the controller", "体感倾斜转向", "體感傾斜轉向", "ジャイロ操舵"), {{"off", tr("Does nothing", "关闭", "關閉", "オフ")}, {"on", tr("Steers", "开启", "開啟", "オン")}}, tilts ? "on" : "off", [&in, p, steer](const std::string& v) {
                    gt3r::InputSource tilt;
                    tilt.kind = gt3r::InputSource::Kind::Tilt;
                    if (v == "on") in.bind_race(p, steer.target, tilt, false);
                    else in.clear_race_target(p, steer.target, gt3r::BindingSet::Keyboard);
                });
        }
        rows_.pick(tr("Keyboard", "键盘辅助驾驶", "鍵盤輔助駕駛", "キーボード併用"), {{"off", tr("Does nothing while a controller is there", "连接手柄时禁用", "連線手把時停用", "コントローラー接続時は無効")}, {"on", tr("Also drives", "同时生效", "同時生效", "常に有効")}}, in.keyboard_enabled(p) ? "on" : "off", [&in, p](const std::string& v) { in.set_keyboard(p, v == "on"); });

        steering_rows(p);

        rows_.heading(tr("Race controls", "比赛按键绑定", "比賽按鍵綁定", "レース操作割り当て"));
        const auto add = [&](const Binding& b) {
            bound_.resize(rows_.rows.size());
            PageRow& r = rows_.action(b.label, bound(in, b), tr("bind", "改键", "改鍵", "割り当て"), [this, &in, b] { begin(in, b, true); });
            r.other = [this, &in, b] { begin(in, b, false); }, r.other_hint = tr("Add binding", "追加按键", "追加按鍵", "追加割り当て");
            r.clear = [this, &in, b] { guard_edit(in, b, [this, &in, b] { clear(in, b), changed_ = true; }); };
            if (capturing_ && target_.label == b.label && target_.menu == b.menu && target_.action == b.action)
                r.value = releasing_ ? tr("let go first", "请先松手", "請先放手", "先に離してください") : tr("press it now", "请按下按键", "請按下按鍵", "入力待ち...");
            bound_.push_back(b);
        };
        for (const Binding& b : bindings(in)) add(b);
        rows_.action(tr("Every race control", "重置全部比赛键位", "重設全部比賽鍵位", "レース操作を初期化"),
                     in.is_race_custom(p) ? tr("as bound here", "当前已自定义", "目前為自訂", "カスタム中") : tr("as it comes", "默认状态", "預設狀態", "デフォルト"),
                     tr("as it comes", "恢复默认", "恢復預設", "初期化"), [&in, p] { in.set_race_layout(p, in.race_layout(p)); });
        rows_.heading(tr("Clutch and H-pattern shifter (manual gearbox)", "离合器与 H 型排挡（手动挡）", "離合器與 H 型排檔（手排）", "クラッチ・Hパターンシフター（MT）"));
        Binding clutch;
        clutch.label = tr("Clutch", "离合器", "離合器", "クラッチ");
        clutch.target = gt3r::clutch_target();
        add(clutch);
        if (bound(in, clutch) != "-") {
            const float grip = in.clutch_grip(p), engaged = in.clutch_engaged(p);
            rows_.slider(tr("Clutch starts to grip at", "离合器半联动点", "離合器半聯動點", "クラッチ結合開始"), grip, gt3r::InputManager::kClutchGapMin, 1, 0.01f,
                         [](float v) { return percent(v) + tr(" pressed", " 行程", " 行程", " 踏込"); },
                         [&in, p](float v) { in.set_clutch_grip(p, v); });
            rows_.slider(tr("Clutch fully engaged at", "离合器完全结合点", "離合器完全結合點", "クラッチ完全結合"), engaged, 0, 1 - gt3r::InputManager::kClutchGapMin, 0.01f,
                         [](float v) { return percent(v) + tr(" pressed", " 行程", " 行程", " 踏込"); },
                         [&in, p](float v) { in.set_clutch_engaged(p, v); });
        }
        for (int gear = 0; gear < gt3r::kGearSlotCount; ++gear) {
            Binding gate;
            gate.label = gear == 0 ? std::string(tr("Gear R", "倒挡 (R)", "倒檔 (R)", "リバース (R)"))
                                   : std::string(tr("Gear ", "挡位 ", "檔位 ", "ギア ")) + std::to_string(gear);
            gate.target = gt3r::gear_slot(gear);
            add(gate);
        }
        rows_.heading(tr("Songs (any buttons or keys, held together)", "切歌快捷键（支持组合键）", "切歌快速鍵（支援組合鍵）", "BGM切替（同時押し対応）"));
        for (const gt3r::PadAction a : {gt3r::PadAction::NextSong, gt3r::PadAction::PreviousSong}) {
            Binding b;
            b.label = a == gt3r::PadAction::NextSong ? tr("Next song", "下一首歌曲", "下一首歌曲", "次の曲") : tr("Song before", "上一首歌曲", "上一首歌曲", "前の曲"), b.action = int(a);
            add(b);
        }
        rows_.heading(tr("Menu buttons", "菜单按键绑定", "選單按鍵綁定", "メニューボタン割り当て"));
        for (const auto& [name, button] : {std::pair<const char*, PadButton>{tr("Cross (confirm)", "确认 (Cross)", "確認 (Cross)", "決定 (Cross)"), PadButton::Cross},
                                           {tr("Triangle (back)", "返回 (Triangle)", "返回 (Triangle)", "戻る (Triangle)"), PadButton::Triangle},
                                           {tr("Circle", "圆圈 (Circle)", "圓圈 (Circle)", "丸 (Circle)"), PadButton::Circle},
                                           {tr("Square", "方块 (Square)", "方塊 (Square)", "四角 (Square)"), PadButton::Square},
                                           {tr("Up", "上 (Up)", "上 (Up)", "上 (Up)"), PadButton::Up},
                                           {tr("Down", "下 (Down)", "下 (Down)", "下 (Down)"), PadButton::Down},
                                           {tr("Left", "左 (Left)", "左 (Left)", "左 (Left)"), PadButton::Left},
                                           {tr("Right", "右 (Right)", "右 (Right)", "右 (Right)"), PadButton::Right},
                                           {"L1", PadButton::L1}, {"R1", PadButton::R1}, {"L2", PadButton::L2}, {"R2", PadButton::R2},
                                           {tr("Start", "开始 (+ / Start)", "開始 (+ / Start)", "スタート (+ / Start)"), PadButton::Start},
                                           {tr("Select", "选择 (- / Select)", "選擇 (- / Select)", "セレクト (- / Select)"), PadButton::Select}})
            add(this->button(name, button, true));
        rows_.action(tr("Every menu button", "重置全部菜单按键", "重設全部選單按鍵", "メニューボタンを初期化"),
                     in.is_custom(p) ? tr("as bound here", "当前已自定义", "目前為自訂", "カスタム中") : tr("as it comes", "默认状态", "預設狀態", "デフォルト"),
                     tr("as it comes", "恢复默认", "恢復預設", "初期化"), [&in, p] { in.reset_bindings(p); });
        bound_.resize(rows_.rows.size());
    }

    // The game's steering options (its Options' Steering page), this player's.
    void steering_rows(int p) {
        rows_.heading(tr("Steering (the game's own options)", "转向辅助（游戏内置选项）", "轉向輔助（遊戲內建選項）", "ステアリング（ゲーム内設定）"));
        GameOptions* o = options_->state() ? options_.get() : nullptr;
        if (!o) {
            rows_.info(options_->why(), "");
            return;
        }
        rows_.pick(tr("Active steering", "主动转向辅助", "主動轉向輔助", "アクティブステアリング"), {{"off", tr("Not used", "关闭", "關閉", "オフ")}, {"on", tr("Helps against spins", "开启（防打滑甩尾）", "開啟（防打滑甩尾）", "オン（スピン軽減）")}}, o->active_steering(p) ? "on" : "off",
                   [o, p](const std::string& v) { o->set_active_steering(p, v == "on"); });
        rows_.pick(tr("Steering type (GT FORCE, Driving Force)", "方向盘转向模式", "方向盤轉向模式", "ステアリングタイプ"),
                   {{"AMATEUR", tr("Amateur", "业余", "業餘", "アマチュア")}, {"PROFESSIONAL", tr("Professional", "专业", "專業", "プロフェッショナル")}, {"SIMULATION", tr("Simulation", "拟真", "擬真", "シミュレーション")}},
                   o->steering_type(p), [o, p](const std::string& v) { o->set_steering_type(p, v); });
        rows_.pick(tr("Power assist (Driving Force Pro)", "动力转向助力", "動力轉向助力", "パワーステアリング"), {{"off", tr("None", "关闭", "關閉", "オフ")}, {"on", tr("Assisted", "开启", "開啟", "オン")}}, o->power_assist(p) ? "on" : "off",
                   [o, p](const std::string& v) { o->set_power_assist(p, v == "on"); });
        rows_.pick(tr("Force strength (Driving Force Pro)", "方向盘力反馈强度", "方向盤力回饋強度", "フォース強度"), {{"0", tr("Weak", "轻", "輕", "弱")}, {"1", tr("Strong", "重", "重", "強")}}, o->force_strength(p) > 0 ? "1" : "0",
                   [o, p](const std::string& v) { o->set_force_strength(p, v == "1" ? 1 : 0); });
    }

    static Binding button(const char* label, PadButton b, bool menu = false) {
        Binding x;
        x.label = label, x.menu = menu;
        x.target.kind = PadTarget::Kind::Button, x.target.button = b;
        return x;
    }
    static Binding axis(const char* label, gt3r::InputSource::Half half) {
        Binding x;
        x.label = label;
        x.target.kind = PadTarget::Kind::Axis, x.target.axis = gt3r::PadAxis::LX, x.target.half = half;
        return x;
    }
    // A race pad axis, by the engine's name for it.
    static Binding axis(gt3r::InputSource::Half half, gt3r::PadAxis on) {
        Binding x;
        x.target.kind = PadTarget::Kind::Axis, x.target.axis = on, x.target.half = half;
        if (on == gt3r::PadAxis::RX && half == gt3r::InputSource::Half::Full) x.label = tr("Look left / right", "左右环视（摇杆轴）", "左右環視（搖桿軸）", "左右を見る（軸）");
        else if (on == gt3r::PadAxis::RY && half == gt3r::InputSource::Half::Full) x.label = tr("Look ahead / behind", "前后环视（摇杆轴）", "前後環視（搖桿軸）", "前後を見る（軸）");
        else if (on == gt3r::PadAxis::RX && half == gt3r::InputSource::Half::Negative) x.label = tr("Look left", "向左看", "向左看", "左を見る");
        else if (on == gt3r::PadAxis::RX && half == gt3r::InputSource::Half::Positive) x.label = tr("Look right", "向右看", "向右看", "右を見る");
        else x.label = std::string(gt3r::race_action_name(x.target));
        return x;
    }

    std::vector<Binding> bindings(const gt3r::InputManager& in) const {
        const bool wheel = in.wheel_steering(player_);
        std::vector<Binding> out{axis(tr("Steer (an axis)", "转向（摇杆轴）", "轉向（搖桿軸）", "ステアリング（軸）"), gt3r::InputSource::Half::Full),
                                 axis(tr("Steer left", "向左转", "向左轉", "左へ曲がる"), gt3r::InputSource::Half::Negative),
                                 axis(tr("Steer right", "向右转", "向右轉", "右へ曲がる"), gt3r::InputSource::Half::Positive),
                                 button(tr("Accelerate", "油门", "油門", "アクセル"), PadButton::Cross),
                                 button(tr("Brake", "刹车", "煞車", "ブレーキ"), PadButton::Square),
                                 button(tr("Handbrake", "手刹", "手煞車", "サイドブレーキ"), PadButton::Circle),
                                 button(tr("Reverse", "倒车", "倒車", "リバース"), PadButton::Triangle)};
        // The nitrous (player_controls.h kNitrousControl): the engine's extra control, on every device.
        Binding nitrous;
        nitrous.label = tr("Nitrous", "氮气加速 (NOS)", "氮氣加速 (NOS)", "ナイトロ (NOS)"), nitrous.target = gt3r::extra_control(input::kNitrousControl);
        if (wheel) {
            for (const Binding& b : {button(tr("Right paddle", "右换挡拨片", "右換檔撥片", "右パドル"), PadButton::R1),
                                     button(tr("Left paddle", "左换挡拨片", "左換檔撥片", "左パドル"), PadButton::L1),
                                     button(tr("Lever: shift up", "挡杆：升档", "檔桿：升檔", "レバー：シフトアップ"), PadButton::R2),
                                     button(tr("Lever: shift down", "挡杆：降档", "檔桿：降檔", "レバー：シフトダウン"), PadButton::L2),
                                     button(tr("Change view", "切换视角", "切換視角", "視点切替"), PadButton::Select, true),
                                     button(tr("Look back (wheel's Down)", "向后看（方向盘下键）", "向後看（方向盤下鍵）", "後方確認（下ボタン）"), PadButton::Down),
                                     button(tr("Ghost (wheel's Up)", "幽灵车开关（方向盘上键）", "幽靈車開關（方向盤上鍵）", "ゴースト切替（上ボタン）"), PadButton::Up),
                                     button(tr("Pause", "暂停", "暫停", "ポーズ"), PadButton::Start)})
                out.push_back(b);
            out.push_back(nitrous);
        } else {
            // The look round the car after Look back, as the shared engine's settings have it (gt3r::race_action_name): the
            // right stick on the whole axes, buttons and keys on Look left / right (RX's halves; behind is Look back's).
            // Look left / right lists its stick only, its halves having rows of their own; Look ahead / behind its halves too.
            using H = gt3r::InputSource::Half;
            Binding ahead = axis(H::Full, gt3r::PadAxis::RY);
            ahead.halves = true;
            for (const Binding& b : {button(tr("Shift up", "升档", "升檔", "シフトアップ"), PadButton::R2),
                                     button(tr("Shift down", "降档", "降檔", "シフトダウン"), PadButton::L2),
                                     button(tr("Change view", "切换视角", "切換視角", "視点切替"), PadButton::R1),
                                     button(tr("Look back", "向后看", "向後看", "後方確認"), PadButton::L1),
                                     axis(H::Full, gt3r::PadAxis::RX), ahead, axis(H::Negative, gt3r::PadAxis::RX), axis(H::Positive, gt3r::PadAxis::RX),
                                     nitrous,
                                     button(tr("Driving line (license tests)", "引导线（驾照考试）", "引導線（駕照考試）", "ガイドライン（ライセンス）"), PadButton::Down),
                                     button(tr("Ghost", "幽灵车显示", "幽靈車顯示", "ゴースト表示"), PadButton::Up),
                                     button(tr("Pause", "暂停", "暫停", "ポーズ"), PadButton::Start)})
                out.push_back(b);
        }
        return out;
    }

    bool tilt_bound(const gt3r::InputManager& in, const PadTarget& target) const {
        for (const gt3r::Binding& x : in.race_profile(player_).bindings)
            if (x.target == target && x.source.kind == gt3r::InputSource::Kind::Tilt) return true;
        return false;
    }

    std::string bound(const gt3r::InputManager& in, const Binding& b) const {
        std::string out;
        if (b.action >= 0) {
            for (const gt3r::Chord& c : in.actions(player_).of(gt3r::PadAction(b.action))) out += (out.empty() ? "" : ", ") + in.describe(player_, c);
            return out.empty() ? "-" : out;
        }
        const gt3r::Profile& p = b.menu ? in.profile(player_) : in.race_profile(player_);
        // (under "original" the menu bindings, each on the race control it does: input::original_race_copy)
        const bool original = !b.menu && in.race_uses_menu_pad(player_) && !in.wheel_steering(player_);
        for (const gt3r::Binding& x : p.bindings)
            for (const gt3r::Binding& r : original ? input::original_race_copy(x) : std::vector<gt3r::Binding>{x})
                if (r.target == b.target) out += (out.empty() ? "" : ", ") + in.describe(player_, r.source);
                else if (b.halves && r.target.kind == PadTarget::Kind::Axis && r.target.axis == b.target.axis)
                    out += (out.empty() ? "" : ", ") + std::string(r.target.half == gt3r::InputSource::Half::Positive ? "+" : "-") + in.describe(player_, r.source);
        return out.empty() ? "-" : out;
    }

    void save(App& app) {
        input::save_config(app.input(), app.config());
        wheel_.save(app.config());
        app.save_config();
        changed_ = false;
    }

    int player_ = 0;
    bool to_game_ = false;                  // opened from the game's pages (the Options' controller pages): back goes to them
    std::string first_row_;                 // the row of the section the page was opened at, selected once the rows are there
    std::shared_ptr<GameOptions> options_;  // the game's own options shown here
    gt3r::MenuScroll meters_;
    PageQuestion confirm_;                 // Replace your custom bindings? (guard_edit)
    std::string message_;                   // a write of the saved game that failed
    std::string note_;                      // why the last input was not bound, for note_left_ seconds
    double note_left_ = 0;
    input::WheelSettings wheel_;
    PageRows rows_;
    std::vector<std::optional<Binding>> bound_; // per row: what it binds
    Binding target_;                            // being captured
    double capture_left_ = 0;                   // seconds before the capture gives up
    int chord_ = -1;
    bool replace_ = true, capturing_ = false, releasing_ = false, changed_ = false;
    double test_left_ = 0;
};

} // namespace

std::unique_ptr<Screen> make_controls_screen(App& app, int player, bool to_game, ControlsSection section, std::shared_ptr<GameOptions> options) {
    return std::make_unique<ControlsScreen>(app, std::clamp(player, 0, gt3r::InputManager::kMaxPlayers - 1), to_game, section, std::move(options));
}

} // namespace gt4r
