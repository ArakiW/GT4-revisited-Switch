#include "gt4r/app/race_online_ui.h"

#include "gt4r/app/ui_lang.h"
#include "gt4r/net/net_race.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace gt4r {

namespace {

constexpr float kListTop = 122;                           // the players' list: under the lap times
constexpr std::array<OnlineRaceUi::Choice, 4> kChoices{OnlineRaceUi::Choice::Resume, OnlineRaceUi::Choice::Camera, OnlineRaceUi::Choice::Gearbox, OnlineRaceUi::Choice::Retire};

const char* row_label(size_t i) {
    switch (i) {
    case 0: return tr("Resume", "继续比赛", "繼續比賽", "再開");
    case 1: return tr("Camera", "视角", "視角", "視点");
    case 2: return tr("Gearbox", "变速箱", "變速箱", "ミッション");
    default: return tr("Retire to lobby", "退赛并返回大厅", "退賽並返回大廳", "ロビーへリタイア");
    }
}
} // namespace

void OnlineRaceUi::frame(net::NetRace& net, double dt) {
    for (net::NetRace::Message& m : net.take_messages()) messages_.post(std::move(m.text), std::move(m.key), std::move(m.by));
    messages_.tick(dt);
}

void OnlineRaceUi::draw_race(Ui& ui, const net::NetRace& net, const std::vector<gt3r::OnlineRaceLabel>& labels, const std::vector<int>& places) {
    std::vector<gt3r::OnlineRaceCar> cars;
    for (const net::NetRace::Standing& s : net.standings()) {
        gt3r::OnlineRaceCar c;
        c.name = s.player;
        c.ours = s.ours, c.retired = s.retired, c.finished = s.finished, c.ghost = s.ghost;
        // (with the map's letter: the car's entry)
        if (s.car < net.seats().size()) c.letter = char('A' + std::min<size_t>(net.seats()[s.car], 25));
        if (s.ghost && std::string(s.ghost_reason).rfind("round trip", 0) == 0) c.note = tr("slow link", "连接缓慢", "連線緩慢", "通信遅延");
        cars.push_back(std::move(c));
    }
    std::vector<size_t> order(cars.size());
    std::iota(order.begin(), order.end(), size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return a < places.size() && b < places.size() && places[a] < places[b]; });
    gt3r::draw_online_names(ui, cars, labels);
    gt3r::draw_online_list(ui, cars, order, ui.width() - 8, kListTop);
}

void OnlineRaceUi::draw_messages(Ui& ui, const net::NetRace& net) {
    float y = 80;
    auto line = [&](const std::string& text, float opacity) {
        const float w = std::ceil(Ui::text_width(text)) + 16, x = std::floor((ui.width() - w) / 2);
        ui.fill(x, y, w, 18, Color{0, 0, 0, u8(170 * opacity)});
        ui.text(x + 8, y + 5, text, Color{colors::kText.r, colors::kText.g, colors::kText.b, u8(255 * opacity)});
        y += 20;
    };
    if (net.phase() == net::NetRace::Phase::Loading) line(tr("Waiting for the other players...", "正在等待其他玩家...", "正在等待其他玩家...", "他のプレイヤーを待っています..."), 1);
    else if (net.phase() == net::NetRace::Phase::Ready) line(tr("Get ready!", "准备就绪！", "準備就緒！", "まもなく開始！"), 1);
    for (const net::RaceMessages::Line& m : messages_.lines()) line(m.text, m.opacity);
}

void OnlineRaceUi::draw_pause_note(Ui& ui) {
    // (under the window: the mirror and the time are above it)
    const std::string note = tr("Online: the race goes on, your car has no input", "在线比赛进行中，车辆当前无操控输入", "線上比賽進行中，車輛目前無操控輸入", "オンライン対戦中：レース進行中・操作入力なし");
    const float nw = std::ceil(Ui::text_width(note)) + 16, nx = std::floor((ui.width() - nw) / 2);
    ui.fill(nx, 222, nw, 18, Color{0, 0, 0, 170});
    ui.text(nx + 8, 227, note, colors::kAccent);
    const float w = ui.touch() ? 110 : 145;
    options_ = {ui.safe().right() - w - 5, ui.safe().y + 4, w, ui.touch() ? 46.0f : 32.0f};
    gt3r::menu_button(ui, options_, ui.touch()
                                        ? tr("More options", "更多选项", "更多選項", "その他")
                                        : tr("{Select} More options", "{Select} 更多选项", "{Select} 更多選項", "{Select} その他"));
    ui.touch_first(options_);
}

bool OnlineRaceUi::options_tapped(const App& app) const {
    for (const auto& a : app.pointer())
        if (a.kind == gt3r::MenuAction::Kind::Click && options_.contains(a.x, a.y)) return true;
    return false;
}

OnlineRaceUi::Choice OnlineRaceUi::update_list(App& app, const MenuInput& m) {
    using Kind = gt3r::MenuAction::Kind;
    if (retire_.active()) return retire_.update(m, app.pointer()) ? Choice::Retire : Choice::None;
    for (const auto& a : app.pointer()) {
        if (a.kind == Kind::Back) return Choice::Resume;
        if (a.kind != Kind::Hover && a.kind != Kind::Click) continue;
        const auto* hit = hits_.at(a.x, a.y);
        if (!hit) continue;
        row_ = hit->id;
        if (a.kind == Kind::Click) {
            if (kChoices[size_t(row_)] != Choice::Retire) return kChoices[size_t(row_)];
            retire_.ask(tr("Retire from the race?", "确定退出比赛？", "確定退出比賽？", "レースをリタイアしますか？"),
                        tr("You will return to the lobby.", "退出后将返回联机大厅。", "退出後將返回連線大廳。", "オンラインロビーに戻ります。"),
                        tr("Retire", "退出比赛", "退出比賽", "リタイア"));
            return Choice::None;
        }
    }
    const int n = int(kChoices.size());
    row_ = (row_ + m.vertical() + n) % n;
    if (m.pressed(PadButton::Circle) || m.pressed(PadButton::Triangle) || m.pressed(PadButton::Start)) return Choice::Resume;
    return m.pressed(PadButton::Cross) ? kChoices[size_t(row_)] : Choice::None;
}

void OnlineRaceUi::draw_list(Ui& ui, const std::string& view, bool automatic) {
    const auto& p = ui.palette();
    const float pitch = ui.touch() ? 46 : 30;
    const float w = std::min(ui.safe().w - 16, 380.0f), h = 44 + pitch * float(kChoices.size());
    const float x = ui.safe().x + (ui.safe().w - w) / 2, y = ui.safe().y + (ui.safe().h - h) / 2;
    ui.fill(0, 0, ui.width(), ui.height(), Color{0,0,0,126});
    ui.fill(x, y, w, h, p.paper);
    ui.gradient({x, y, w, 44}, p.chrome, p.panel);
    ui.label({x + 12, y, w - 24, 44}, tr("Online race in progress", "在线比赛进行中", "線上比賽進行中", "オンラインレース進行中"), 19, p.ink, 0, gt3r::FontFace::Title);
    hits_.clear();
    for (size_t i = 0; i < kChoices.size(); ++i) {
        const gt3r::UiRect r{x, y + 44 + float(i) * pitch, w, pitch};
        const std::string value = kChoices[i] == Choice::Camera ? view :
                                  kChoices[i] == Choice::Gearbox ? (automatic ? tr("Automatic", "自动挡", "自排", "AT") : tr("Manual", "手动挡", "手排", "MT")) : "";
        gt3r::menu_row(ui, r, row_label(i), value, int(i) == row_, true);
        hits_.add(r, int(i));
    }
    retire_.draw(ui);
}

} // namespace gt4r
