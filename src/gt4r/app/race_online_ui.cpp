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
constexpr float kRowsTop = 110, kRowH = 16, kLeft = 100;  // Select's list: left of the middle by kLeft
constexpr std::array<OnlineRaceUi::Choice, 4> kChoices{OnlineRaceUi::Choice::Resume, OnlineRaceUi::Choice::Camera, OnlineRaceUi::Choice::Gearbox, OnlineRaceUi::Choice::Retire};

const char* row_label(size_t i) {
    switch (i) {
    case 0: return tr("Resume", "继续比赛", "繼續比賽", "再開");
    case 1: return tr("Camera", "视角", "視角", "視点");
    case 2: return tr("Gearbox", "变速箱", "變速箱", "ミッション");
    default: return tr("Retire (back to lobby)", "退赛（返回大厅）", "退賽（返回大廳）", "リタイア（ロビーへ）");
    }
}

int row_at(float width, float x, float y) {
    const float x0 = width / 2 - kLeft;
    if (x < x0 - 4 || x >= x0 + 204) return -1;
    for (int i = 0; i < int(kChoices.size()); ++i)
        if (const float top = kRowsTop + float(i) * kRowH - 3; y >= top && y < top + 14) return i;
    return -1;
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
    const std::string hint = Ui::expand_prompts(tr("{Select} more options", "{Select} 更多选项", "{Select} 更多選項", "{Select} その他オプション"));
    const float w = std::ceil(Ui::text_width(hint)) + 16;
    ui.fill(ui.width() - w - 8, 8, w, 18, Color{0, 0, 0, 150});
    ui.text(ui.width() - w, 13, hint, colors::kText);
}

OnlineRaceUi::Choice OnlineRaceUi::update_list(App& app, const MenuInput& m) {
    using Kind = gt3r::PointerInput::Action::Kind;
    for (const gt3r::PointerInput::Action& a : app.pointer()) {
        if (a.kind != Kind::Hover && a.kind != Kind::Click) continue;
        const int i = row_at(width_, a.x, a.y);
        if (i < 0) continue;
        if (a.kind == Kind::Click && i == row_) return kChoices[size_t(i)];
        row_ = i;
    }
    const int n = int(kChoices.size());
    row_ = (row_ + m.vertical() + n) % n;
    if (m.pressed(PadButton::Circle) || m.pressed(PadButton::Triangle) || m.pressed(PadButton::Start)) return Choice::Resume;
    return m.pressed(PadButton::Cross) ? kChoices[size_t(row_)] : Choice::None;
}

void OnlineRaceUi::draw_list(Ui& ui, const std::string& view, bool automatic) {
    width_ = ui.width();
    ui.fill(0, 0, ui.width(), Ui::kHeight, Color{0, 0, 0, 120});
    const float x = ui.width() / 2 - kLeft, n = float(kChoices.size());
    ui.fill(x - 10, kRowsTop - 24, 220, 24 + n * kRowH + 10, Color{20, 22, 28, 230});
    ui.text(x, kRowsTop - 16, tr("MENU (RACE GOES ON)", "菜单（比赛继续进行）", "選單（比賽繼續進行）", "メニュー（レース進行中）"), colors::kAccent);
    for (size_t i = 0; i < kChoices.size(); ++i) {
        const float y = kRowsTop + float(i) * kRowH;
        if (int(i) == row_) ui.fill(x - 4, y - 3, 208, 14, colors::kHighlight);
        std::string s = row_label(i);
        if (kChoices[i] == Choice::Camera) s += ": " + view;
        if (kChoices[i] == Choice::Gearbox) s += automatic ? ": AT" : ": MT";
        ui.text(x, y, s, colors::kText);
    }
}

} // namespace gt4r
