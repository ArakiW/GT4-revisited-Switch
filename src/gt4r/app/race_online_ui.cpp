#include "gt4r/app/race_online_ui.h"
#include "gt4r/app/ui_lang.h"

#include "gt4r/net/net_race.h"
#include "gt4r/race/race_display.h"
#include "gt4r/race/race_flow.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace gt4r {

namespace {

// Text over the race's picture: its dark copy under it.
void shadowed(Ui& ui, float x, float y, const std::string& s, Color c) {
    ui.text(x + 1, y + 1, s, Color{0, 0, 0, u8(c.a * 3 / 4)});
    ui.text(x, y, s, c);
}

std::string racing_names(const net::NetRace& net) {
    std::string out;
    for (const net::NetRace::Standing& s : net.standings())
        if (!s.finished && !s.retired && !s.ours) out += (out.empty() ? "" : ", ") + s.player;
    return out;
}

} // namespace

void OnlineRaceUi::frame(net::NetRace& net, double dt) {
    for (net::NetRace::Message& m : net.take_messages()) messages_.post(std::move(m.text), std::move(m.key), std::move(m.by));
    messages_.tick(dt);
}

void OnlineRaceUi::draw_race(Ui& ui, const net::NetRace& net, const std::vector<Label>& labels, const std::vector<int>& places) {
    const std::vector<net::NetRace::Standing> cars = net.standings();
    // The names, the far ones first.
    std::vector<Label> order = labels;
    std::stable_sort(order.begin(), order.end(), [](const Label& a, const Label& b) { return a.distance > b.distance; });
    for (const Label& l : order) {
        if (!l.seen || l.car >= cars.size() || cars[l.car].ours || cars[l.car].retired || l.distance > 150) continue;
        const net::NetRace::Standing& c = cars[l.car];
        const float fade = std::clamp((150 - l.distance) / 40, 0.0f, 1.0f);
        const float w = Ui::text_width(c.player) + 8;
        const u8 a = u8((c.ghost ? 110 : 220) * fade);
        ui.fill_round(l.x - w / 2, l.y - 13, w, 13, 3, Color{0, 0, 0, u8(a / 2)});
        ui.text(l.x - w / 2 + 4, l.y - 12, c.player, Color{255, 255, 255, a});
    }
    // The players in race order.
    std::vector<size_t> by_place(cars.size());
    std::iota(by_place.begin(), by_place.end(), size_t(0));
    std::stable_sort(by_place.begin(), by_place.end(), [&](size_t a, size_t b) { return a < places.size() && b < places.size() && places[a] < places[b]; });
    float y = 122;
    for (size_t k = 0; k < by_place.size(); ++k) {
        const net::NetRace::Standing& c = cars[by_place[k]];
        const Color color = c.retired ? Color{150, 150, 150, 160} : c.ours ? Color{255, 214, 90, 235} : Color{255, 255, 255, 220};
        // (with the map's letter: the car's entry)
        std::string line = std::to_string(k + 1) + "  " + Ui::elide(c.player, 92) + (by_place[k] < net.seats().size() ? std::string("  ") + char('A' + std::min<size_t>(net.seats()[by_place[k]], 25)) : std::string());
        if (c.retired) line += tr("  out", "  退赛", "  退賽", "  リタイア");
        else if (c.finished) line += tr("  finished", "  已完赛", "  已完賽", "  完走");
        else if (const std::string why = c.ghost ? c.ghost_reason : ""; !why.empty() && why != "the start" && why != "finished")
            line += why.rfind("round trip", 0) == 0 ? tr("  (slow link)", "  (网络延迟)", "  (網路延遲)", "  (回線遅延)") : "  (" + why + ")";
        shadowed(ui, ui.width() - 8 - Ui::text_width(line), y, line, color);
        y += 12;
    }
    float my = 262;
    for (const net::RaceMessages::Line& m : messages_.lines()) {
        const u8 a = u8(255 * m.opacity);
        ui.text_center(my + 1, m.text, Color{0, 0, 0, u8(a * 3 / 4)});
        ui.text_center(my, m.text, Color{255, 255, 255, a});
        my += 13;
    }
}

void OnlineRaceUi::draw_waiting(Ui& ui, const net::NetRace& net) {
    if (net.phase() == net::NetRace::Phase::Racing || net.phase() == net::NetRace::Phase::Over || (net.phase() == net::NetRace::Phase::Ready && net.start_in() < 0.3)) return;
    const char* text = net.phase() == net::NetRace::Phase::Loading
                           ? tr("Waiting for the other players...", "正在等待其他玩家加载...", "正在等待其他玩家載入...", "他のプレイヤーを待っています...")
                           : tr("Everyone is here.", "全员就绪。", "全員就緒。", "全員揃いました。");
    const float w = Ui::text_width(text) + 24;
    ui.fill_round((ui.width() - w) / 2, 250, w, 20, 5, Color{0, 0, 0, 160});
    ui.text_center(254, text, colors::kText);
}

void OnlineRaceUi::draw_pause(Ui& ui, bool host, bool leaving) {
    const float w = 340, h = 84, x = (ui.width() - w) / 2, y = 130;
    ui.fill_round(x, y, w, h, 6, Color{12, 14, 20, 225});
    ui.frame_round(x, y, w, h, 6, 1, colors::kOutline);
    ui.text_center(y + 10, tr("The race goes on", "联机比赛不会暂停", "連線比賽不會暫停", "レースは進行中です"), colors::kAccent);
    if (leaving) {
        ui.text_center(y + 30,
                       host ? tr("Leave the race? The others race on; the lobby stays.", "确认退出比赛？其他玩家将继续比赛，房间保持开放。", "確認退出比賽？其他玩家將繼續比賽，房間保持開放。", "レースを抜けますか？他プレイヤーは続行しロビーは維持されます。")
                            : tr("Leave the race? The lobby stays.", "确认退出比赛？房间将保持开放。", "確認退出比賽？房間將保持開放。", "レースを抜けますか？ロビーは維持されます。"),
                       colors::kText);
        ui.text_center(y + 58, tr("{Cross}: leave   {Triangle}: race on", "{Cross}: 退出比赛   {Triangle}: 继续驾驶", "{Cross}: 退出比賽   {Triangle}: 繼續駕駛", "{Cross}: 抜ける   {Triangle}: 走行再開"), colors::kDim);
    } else {
        ui.text_center(y + 30, tr("It stops for nobody: the car rolls on without you.", "比赛实时进行，你的车辆将在无人操控下滑行。", "比賽即時進行，你的車輛將在無人操控下滑行。", "オンラインのため停止せず、車両は惰性で進みます。"), colors::kDim);
        ui.text_center(y + 58, tr("{Start}: race on   {Square}: leave the race", "{Start}: 继续驾驶   {Square}: 退出比赛", "{Start}: 繼續駕駛   {Square}: 退出比賽", "{Start}: 走行再開   {Square}: レースを抜ける"), colors::kDim);
    }
}

void OnlineRaceUi::draw_results_hint(Ui& ui, const net::NetRace& net, bool host) {
    std::string line;
    if (net.lost()) line = tr("The connection was lost.   {Cross}: back to the menus", "连接已断开。   {Cross}: 返回菜单", "連線已斷開。   {Cross}: 返回選單", "接続が切れました。   {Cross}: メニューへ戻る");
    else if (net.all_done())
        line = host ? tr("{Cross}: everyone back to the lobby", "{Cross}: 全员返回房间", "{Cross}: 全員返回房間", "{Cross}: 全員ロビーへ戻る")
                    : tr("The host takes everyone back to the lobby.   {Cross}: wait in the menus", "等待房主带全员返回房间。   {Cross}: 返回菜单等待", "等待房主帶全員返回房間。   {Cross}: 返回選單等待", "ホストがロビーへ戻します。   {Cross}: メニューで待機");
    else
        line = std::string(tr("Still racing: ", "仍在比赛：", "仍在比賽：", "走行中：")) + racing_names(net) +
               (host ? tr("   {Square}: end the race now", "   {Square}: 立即结束比赛", "   {Square}: 立即結束比賽", "   {Square}: 今すぐ終了")
                     : tr("   {Cross}: wait in the menus", "   {Cross}: 返回菜单等待", "   {Cross}: 返回選單等待", "   {Cross}: メニューで待機"));
    ui.fill(0, Ui::kHeight - 18, ui.width(), 18, Color{0, 0, 0, 170});
    ui.text_center(Ui::kHeight - 14, line, colors::kText);
}

void OnlineRaceUi::draw_left(Ui& ui, const net::NetRace& net, bool host) {
    std::vector<net::NetRace::Standing> cars = net.standings();
    std::stable_sort(cars.begin(), cars.end(), [](const auto& a, const auto& b) {
        if (a.finished != b.finished) return a.finished;
        return a.finished && a.time_units < b.time_units;
    });
    const float w = 360, h = 44 + 16 * float(cars.size()), x = (ui.width() - w) / 2, y = 90;
    ui.fill_round(x, y, w, h, 6, Color{12, 14, 20, 215});
    ui.text_center(y + 10, tr("You left the race", "你已退出比赛", "你已退出比賽", "レースを離脱しました"), colors::kAccent);
    for (size_t i = 0; i < cars.size(); ++i) {
        const float ry = y + 32 + 16 * float(i);
        ui.text(x + 14, ry, cars[i].player, cars[i].ours ? colors::kAccent : colors::kText);
        ui.text_right(x + w - 14, ry,
                      cars[i].finished ? race::format_lap_time(cars[i].time_units / 3)
                                       : cars[i].retired ? std::string(tr("out", "退赛", "退賽", "リタイア"))
                                                         : std::string(tr("racing", "比赛中", "比賽中", "走行中")),
                      colors::kDim);
    }
    draw_results_hint(ui, net, host);
}

} // namespace gt4r
