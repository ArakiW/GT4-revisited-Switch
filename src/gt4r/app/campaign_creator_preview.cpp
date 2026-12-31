#include "gt4r/app/campaign_creator.h"
#include "vfs/vfs.h"

#include <algorithm>

namespace gt4r::campaign {
namespace {

std::string count(size_t n, const char* singular, const char* plural) {
    return std::to_string(n) + " " + (n == 1 ? singular : plural);
}

} // namespace

std::string Creator::page_title(const Panel& p, const Ui& ui) const {
    if (!draft_ || pages_.size() < 2) return p.title;
    const auto& previous = pages_[pages_.size() - 2];
    if (p.page == Page::Overview || previous.page == Page::Overview) return p.title;
    // Leave the current page readable even when the parent is a long car name.
    const auto& parent = p.page == Page::Gate && !p.id.empty() ? p.id : previous.title;
    const float room = ui.safe().w - 140 - Ui::measure(p.title, 21, gt3r::FontFace::Title);
    if (room < 100) return p.title;
    return Ui::elide(parent, std::min(room, ui.safe().w * .32f) * Ui::kBodyEm / 21) + "  /  " + p.title;
}

std::string Creator::source_name(const std::string& source) const {
    if (source.starts_with("disc:")) return std::string(tr("Disc  ", "光盘  ", "光碟  ", "ディスク  ")) + catalog_->disc.key;
    if (source.starts_with("local:")) return tr("This campaign", "本生涯方案", "本生涯方案", "このキャンペーン");
    const auto start = source.find(':');
    if (start == source.npos) return tr("Custom", "自定义", "自訂", "カスタム");
    const auto id = source.substr(start + 1, source.find('/') - start - 1);
    if (source.starts_with("campaign:")) {
        for (const auto& m : installed_) if (m.id == id && m.problem.empty()) return m.name;
    } else if (source.starts_with("mod:")) {
        for (const auto& m : app_.vfs()->mods()) if (m.id == id && !m.name.empty()) return m.name;
    }
    return id;
}

std::string Creator::course_name(const std::string& course) const {
    const auto it = catalog_->courses.find(course);
    return it != catalog_->courses.end() && !it->second.empty() ? it->second : course;
}

// The detail pane is read-only. Keep the facts aligned, but let long names,
// descriptions and requirements wrap and scroll independently of the controls.
struct Creator::Details {
    Creator& editor;
    const Panel& panel;
    const Preview& view;
    Ui& ui;
    const gt3r::MenuPalette& colors;
    const float x, width, height, top;
    float y;
    Details(Creator& editor, const Panel& panel, Ui& ui, gt3r::UiRect box)
        : editor(editor), panel(panel), view(editor.preview_), ui(ui), colors(ui.palette()),
          x(box.x + 16), width(box.w - 32), height(box.h), top(box.y + 12 - panel.details.offset()), y(top) {}

    void text(const std::string& value, float size, Color color, gt3r::FontFace face = gt3r::FontFace::Body) {
        for (const auto& line : Ui::wrap(value, width * Ui::kBodyEm / size)) {
            ui.label({x, y, width, size + 5}, line, size, color, 0, face);
            y += size + 5;
        }
        y += 5;
    }
    void title(const std::string& value) { text(value, 22, colors.ink, gt3r::FontFace::Title); }
    void heading(const std::string& value) { text(value, 17, colors.bright, gt3r::FontFace::Title); }
    void note(const std::string& value) { text(value, 15, colors.muted); }
    void rule() {
        ui.fill(x, y + 7, width, 1, Color{172, 199, 227, 66});
        y += 18;
    }
    void fact(const std::string& label, const std::string& value) {
        const float space = width - Ui::measure(label, 15) - 12;
        if (space < Ui::measure(value, 15)) {
            ui.label({x, y, width, 21}, label, 15, colors.muted);
            y += 21;
            text(value, 15, colors.ink);
        } else {
            ui.label({x, y, width - space, 25}, label, 15, colors.muted);
            ui.label({x + width - space, y, space, 25}, value, 15, colors.ink, 1);
            y += 25;
        }
    }
    void requirements(const Manifest& m) {
        fact(tr("Disc", "适用光盘", "適用光碟", "対象ディスク"), join(m.discs, tr(" or ", " 或 ", " 或 ", " または ")));
        if (!m.parents.empty()) fact(tr("Campaigns", "依赖生涯", "依賴生涯", "必須キャンペーン"), join(m.parents));
        if (!m.mods.empty()) fact(tr("Mods", "依赖 Mod", "依賴 Mod", "必須Mod"), join(m.mods));
        if (!m.liveries.empty()) fact(tr("Liveries", "依赖涂装", "依賴塗裝", "必須カラーリング"), join(m.liveries));
    }
    void conditions(const Gate& gate) {
        if (gate.empty()) return;
        if (gate.conditions.size() > 1)
            heading(gate.any ? tr("Meet any condition", "满足以下任意一项条件", "滿足以下任意一項條件", "いずれかの条件を満たす")
                             : tr("Meet all conditions", "需同时满足以下全部条件", "需同時滿足以下全部條件", "すべての条件を満たす"));
        for (const auto& g : gate.conditions) text(editor.describe(g), 16, colors.ink);
    }
    void show_course(const std::string& course) {
        if (course.empty()) return;
        if (!editor.course_) editor.course_ = std::make_unique<CoursePicker>(editor.app_);
        const float h = std::min(width * .46f, height * (view.page == Page::Round ? .36f : .29f));
        if (editor.course_->draw_preview(course, {x, y, width, h})) y += h + 10;
    }
    void show_car(const std::string& label, int paint) {
        if (!editor.cars_->find(label)) return;
        if (!editor.car_preview_) editor.car_preview_ = std::make_unique<TurningCar>();
        gt3r::PickerCar car;
        car.label = label;
        const float h = std::min(width * .55f, height * .4f);
        editor.car_preview_->draw(editor.app_, {x, y, width, h}, car, paint);
        y += h + 6;
        title(editor.cars_->name(label));
    }

    void setup();
    void hall();
    void event();
    void stock();
    void campaign();
};

void Creator::Details::setup() {
    const auto& disc = editor.catalog_->disc;
    const auto disc_name = disc.description.empty() ? disc.key : disc.description;
    if (panel.page == Page::List) {
        for (const auto& m : editor.installed_) {
            if (m.root != view.id) continue;
            title(m.name);
            if (!m.description.empty()) note(m.description);
            if (!m.author.empty()) fact(tr("Author", "作者", "作者", "作者"), m.author);
            if (!m.version.empty()) fact(tr("Version", "版本", "版本", "バージョン"), m.version);
            rule();
            heading(tr("Requirements", "依赖项", "依賴項", "依存関係"));
            requirements(m);
            rule();
            if (!m.problem.empty()) text(m.problem, 15, colors::kBad);
            else note(tr("Open this campaign to edit it in place. To make a separate version, choose New campaign and use this one as the starting point.",
                         "打开即可直接修改此生涯方案。若需另建分支版本，请选择「新建生涯方案」并以此方案作为模板。",
                         "開啟即可直接修改此生涯方案。若需另建分支版本，請選擇「新建生涯方案」並以此方案作為範本。",
                         "開くとそのまま編集できます。別バージョンを作るには新規作成からこれをベースにしてください。"));
            return;
        }
        title(tr("New campaign", "新建生涯方案", "新建生涯方案", "新規キャンペーン"));
        note(tr("Choose a starting point and give your campaign a name. Each campaign has its own GT Mode saves.",
                "选择初始模板并为方案命名，每个自定义生涯都有各自独立的 GT 模式存档。",
                "選擇初始範本並為方案命名，每個自訂生涯都有各自獨立的 GT 模式存檔。",
                "ベースを選んで名前を付けてください。キャンペーンごとに専用セーブが作成されます。"));
        rule();
        heading(tr("Current disc", "当前光盘", "目前光碟", "現在のディスク"));
    }
    if (panel.page == Page::Create && editor.source_ == Template::Campaign) {
        title(editor.source_name("campaign:" + editor.parent_));
        note(tr("Link to this campaign's events, dealer stock and progression. Your edits stay in the new campaign.",
                "继承该生涯的赛事、车行与进度规则，你的修改会保存在新方案中。",
                "繼承該生涯的賽事、車行與進度規則，你的修改會儲存在新方案中。",
                "このキャンペーンの内容を引き継ぎ、変更分だけ新キャンペーンに保存します。"));
        note(tr("Players need both campaigns installed.", "游玩时需同时安装父级与新建的生涯方案。", "遊玩時需同時安裝父級與新建的生涯方案。", "両方のキャンペーン導入が必要です。"));
    } else if (panel.page == Page::Create && editor.source_ == Template::Empty) {
        title(tr("Empty campaign", "空白生涯", "空白生涯", "空のキャンペーン"));
        note(tr("No events, dealers, licenses or missions. Players start with an empty garage and the disc's starting credits.",
                "不含预设赛事、车行、驾照或任务；玩家以空车库和原盘初始资金开局。",
                "不含預設賽事、車行、駕照或任務；玩家以空車庫和原碟初始資金開局。",
                "イベントやディーラー無しの空状態から開始します。"));
        note(tr("Add a race and a car the player can afford.", "请至少添加一场赛事和一台玩家买得起的车辆。", "請至少新增一場賽事和一台玩家買得起的車輛。", "レースと購入可能な車種を追加してください。"));
    } else {
        title(disc_name);
        fact(tr("Events", "赛事总数", "賽事總數", "イベント数"), std::to_string(editor.catalog_->events.size()));
        fact(tr("Dealer stock lists", "品牌车行列表", "品牌車行列表", "ディーラー数"), std::to_string(editor.catalog_->stock.size()));
        fact(tr("License categories", "驾照考试等级", "駕照考試等級", "ライセンス数"), std::to_string(editor.catalog_->licenses.size()));
        fact(tr("Driving missions", "驾驶任务数量", "駕駛任務數量", "ミッション数"), std::to_string(editor.catalog_->missions.size()));
        if (panel.page == Page::Create) {
            rule();
            note(tr("Start with the disc's GT Mode events, dealer stock, progression and prizes. The mod stores links to the originals and any changes you make.",
                    "以当前光盘的完整 GT 生涯赛事、车行、进度与奖车为起点；Mod 仅保存你的改动增量。",
                    "以目前光碟的完整 GT 生涯賽事、車行、進度與獎車為起點；Mod 僅儲存你的改動增量。",
                    "現在のディスクのGTモードをベースに開始し、変更点のみをModとして保存します。"));
        }
    }
    if (panel.page == Page::Create) {
        rule();
        heading(editor.name_);
        note(tr("You can rename the campaign later. Its ID stays the same so the game can find your saves.",
                "后续可随时修改显示名称；唯一 ID 将保持不变以确保游戏正确识别对应存档。",
                "後續可隨時修改顯示名稱；唯一 ID 將保持不變以確保遊戲正確識別對應存檔。",
                "表示名は後から変更できます。IDはセーブ識別のために固定されます。"));
    }
}

void Creator::Details::hall() {
    const auto& c = *editor.career_;
    const auto& rules = c.rules;
    const bool all = view.page == Page::Halls;
    title(all ? tr("Events", "赛事大厅总览", "賽事大廳總覽", "イベント一覧") : editor.hall_name(view.id));
    if (!all) {
        const auto found = rules.halls.find(view.id);
        if (found != rules.halls.end()) conditions(found->second);
    }
    size_t races = 0, total = 0;
    for (const auto& e : c.events) if (all || e.hall == view.id) ++total, races += e.rounds.size();
    if (!total) {
        note(tr("Add an existing event or create a new one. Empty halls are hidden in GT Mode.",
                "可添加已有赛事或新建自定义赛事；空大厅会在 GT 模式中自动隐藏。",
                "可新增已有賽事或新建自訂賽事；空大廳會在 GT 模式中自動隱藏。",
                "イベントを追加してください。空のホールはGTモードで非表示になります。"));
        return;
    }
    fact(tr("Events", "赛事数", "賽事數", "イベント数"), std::to_string(total));
    fact(tr("Races", "总分站数", "總分站數", "総レース数"), std::to_string(races));
    rule();
    if (all) {
        std::map<std::string, int> counts;
        int dealers = 0;
        for (const auto& e : c.events) {
            if (e.hall.starts_with("dealer:")) ++dealers;
            else ++counts[e.hall];
        }
        for (const auto& hall : editor.catalog_->halls)
            if (const auto it = counts.find(hall.id); it != counts.end()) fact(editor.hall_name(hall.id), std::to_string(it->second));
        if (dealers) fact(tr("One-make races", "厂商单一车型赛", "廠商單一車型賽", "ワンメイク"), std::to_string(dealers));
    } else {
        for (const auto& e : c.events) if (e.hall == view.id) fact(e.title(*editor.catalog_), tr_count(e.rounds.size(), "race", "races", "场", "場", "戦"));
    }
}

void Creator::Details::event() {
    const auto* e = editor.career_->event(view.id);
    if (!e) return;
    if (view.page == Page::Event && view.key == "prizes") {
        const auto cars = editor.career_->prize_cars(*e);
        title(e->title(*editor.catalog_));
        if (cars.empty())
            note(panel.page == Page::Overrides
                     ? tr("Reset the prize car to use the original reward.", "重置奖品车即可恢复原盘奖励。", "重設獎品車即可恢復原碟獎勵。", "リセットすると元の報酬に戻ります。")
                     : tr("No prize car. Select Prizes to add one or change the payouts.", "暂无奖品车，点击「奖金与奖品车」可添加奖车或调整奖金。", "暫無獎品車，點擊「獎金與獎品車」可新增獎車或調整獎金。", "プレゼントカーなし。賞金・プレゼントカーから追加できます。"));
        else {
            show_car(cars.front().car, cars.front().paint);
            if (cars.size() > 1) {
                heading(tr("One car drawn per award", "每次夺冠从中随机抽取 1 台", "每次奪冠從中隨機抽取 1 台", "1台をランダム抽選"));
                for (size_t i = 1; i < cars.size(); ++i) note(editor.cars_->name(cars[i].car));
            }
            rule();
            heading(tr("Prize requirements", "领奖条件", "領獎條件", "獲得条件"));
            note(e->def.championship ? tr("Win the championship.", "赢得整场系列锦标赛冠军。", "贏得整場系列錦標賽冠軍。", "チャンピオンシップ優勝。")
                 : e->rounds.size() == 1 ? tr("Win the race.", "赢得本场比赛冠军。", "贏得本場比賽冠軍。", "レース優勝。")
                                         : tr("Win every race in this event.", "赢得本赛事内全部单场比赛冠军。", "贏得本賽事內全部單場比賽冠軍。", "全レース優勝。"));
            conditions(e->prize_gate);
        }
        return;
    }
    const auto* base = editor.catalog_->event(e->original);
    const auto it = std::find_if(e->rounds.begin(), e->rounds.end(), [&](const auto& r) { return r.id == view.key; });
    if (view.page == Page::Round && it == e->rounds.end()) return;
    const size_t i = it == e->rounds.end() ? 0 : size_t(it - e->rounds.begin());
    if (i >= e->def.races.size()) return;
    const auto& race = e->def.races[i];
    show_course(race.course);
    if (view.page == Page::Round) {
        title(editor.course_name(race.course));
        fact(tr("Event", "所属赛事", "所屬賽事", "イベント"), e->title(*editor.catalog_));
        fact(tr("Race", "分站序号", "分站序號", "レース"), std::to_string(i + 1) + " / " + std::to_string(e->rounds.size()));
        if (panel.page != Page::Round) {
            const auto length = race_length(*e, base, i);
            fact(tr("Campaign", "当前设定", "目前設定", "設定値"), length.minutes ? std::to_string(length.minutes) + tr(" min", " 分钟", " 分鐘", " 分") : tr_count(length.laps, "lap", "laps", "圈", "圈", "周"));
        }
        if (base && i < base->rounds.size()) {
            const auto& original = base->rounds[i];
            rule();
            heading(tr("Disc settings", "原盘原始设定", "原碟原始設定", "ディスク初期設定"));
            if (original.course != race.course) fact(tr("Course", "赛道", "賽道", "コース"), editor.course_name(original.course));
            if (original.minutes) fact(tr("Time limit", "时长", "時長", "制限時間"), std::to_string(original.minutes) + tr(" min", " 分钟", " 分鐘", " 分"));
            else fact(tr("Laps", "圈数", "圈數", "周回数"), std::to_string(original.laps));
            if (!original.prizes.empty()) fact(tr("First place", "冠军奖金", "冠軍獎金", "1位賞金"), credits(100 * original.prizes.front()));
        }
        if (panel.page == Page::Overrides) {
            rule();
            note(tr("Select a change to restore its original value.", "选中任意改动项即可恢复其原始默认值。", "選中任意改動項即可恢復其原始預設值。", "項目を選ぶと元の値に戻せます。"));
        }
    } else {
        title(e->title(*editor.catalog_));
        fact(tr("Format", "赛制", "賽制", "形式"), e->def.championship ? tr("Championship", "系列锦标赛", "系列錦標賽", "チャンピオンシップ") : tr("Single races", "单场比赛", "單場比賽", "シングルレース"));
        fact(tr("Source", "来源", "來源", "ソース"), editor.source_name(e->source));
        fact(tr("Event ID", "赛事 ID", "賽事 ID", "イベントID"), e->id);
        rule();
        if (view.page == Page::Overrides) {
            heading(tr("Restore original settings", "还原原始设定", "還原原始設定", "元の設定に戻す"));
            note(tr("Select a change to restore its original value. Resetting event settings keeps the event in its hall with the same unlock requirements.",
                    "点击任意条目即可还原该项；重置赛事设置会保留大厅归属与解锁条件。",
                    "點擊任意條目即可還原該項；重設賽事設定會保留大廳歸屬與解鎖條件。",
                    "項目を選ぶと元の値に戻ります。ホール配置と解放条件は維持されます。"));
        } else {
            heading(tr("Race order", "赛道分站顺序", "賽道分站順序", "レース順序"));
            for (size_t j = 0; j < e->def.races.size(); ++j) {
                const auto& r = e->def.races[j];
                const auto [laps, minutes] = race_length(*e, base, j);
                fact(std::to_string(j + 1) + ". " + editor.course_name(r.course),
                     minutes ? std::to_string(minutes) + tr(" min", " 分钟", " 分鐘", " 分") : tr_count(laps, "lap", "laps", "圈", "圈", "周"));
            }
        }
    }
}

void Creator::Details::stock() {
    const auto& c = *editor.career_;
    const auto& rules = c.rules;
    switch (view.page) {
    case Page::Dealers: {
        title(tr("Dealer stock", "品牌车行概览", "品牌車行概覽", "ディーラー在庫"));
        std::map<std::string, size_t> totals;
        for (const auto& dealer : c.dealers) totals[dealer.page] += dealer.cars.size();
        fact(tr("New cars", "新车展厅车辆", "新車展廳車輛", "新車"), std::to_string(totals["new"]));
        fact(tr("Legendary cars", "经典名车车辆", "經典名車車輛", "クラシック"), std::to_string(totals["legendary"]));
        fact(tr("Complete cars", "改装整车车辆", "改裝整車車輛", "コンプリートカー"), std::to_string(totals["complete"]));
        rule();
        heading(tr("Used cars", "二手车场", "二手車場", "中古車"));
        fact(tr("Default stock", "默认车源", "預設車源", "初期在庫"), rules.used ? tr("Disc schedule", "原盘轮换表", "原碟輪換表", "ディスク基準") : tr("Empty lots", "空车场", "空車場", "空"));
        fact(tr("Custom weeks", "自定义周数", "自訂週數", "カスタム週"), std::to_string(rules.weeks.size()));
        break;
    }
    case Page::Dealer:
    case Page::Offer: {
        const auto* dealer = c.dealer(view.id);
        if (!dealer) break;
        const auto offer = std::find_if(dealer->cars.begin(), dealer->cars.end(), [&](const auto& o) { return o.car == view.key; });
        if (offer != dealer->cars.end()) {
            show_car(offer->car, 0);
            fact(tr("Dealer", "所属车行", "所屬車行", "ディーラー"), editor.counter_name(dealer->maker, dealer->page));
            if (const auto* car = editor.cars_->find(offer->car)) fact(tr("List price", "原厂定价", "原廠定價", "定価"), credits(car->price));
            if (offer->price) fact(tr("Campaign price", "自定义售价", "自訂售價", "キャンペーン価格"), credits(*offer->price));
            conditions(offer->gate);
        } else {
            title(editor.counter_name(dealer->maker, dealer->page));
            fact(tr("Source", "来源", "來源", "ソース"), editor.source_name(dealer->source));
            fact(tr("Cars for sale", "在售车辆数", "在售車輛數", "販売車種数"), std::to_string(dealer->cars.size()));
            conditions(dealer->gate);
            rule();
            for (const auto& o : dealer->cars) note(editor.cars_->name(o.car));
        }
        break;
    }
    case Page::Used:
    case Page::Week:
    case Page::UsedOffer: {
        if (view.page == Page::Used) {
            title(tr("Weekly used cars", "每周二手车轮换", "每週二手車輪換", "週替わり中古車"));
            note(tr("Stock changes every seven days. After week 100, the schedule starts again.",
                    "车源每 7 个游戏日轮换一次，第 100 周结束后自动从第 1 周重新循环。",
                    "車源每 7 個遊戲日輪換一次，第 100 週結束後自動從第 1 週重新循環。",
                    "7日ごとに在庫が入れ替わり、100週で1周します。"));
            fact(tr("Custom weeks", "自定义周数", "自訂週數", "カスタム週"), std::to_string(rules.weeks.size()));
            break;
        }
        const int week = std::atoi(view.id.c_str());
        const std::string wk = std::string(tr("Week ", "第 ", "第 ", "第")) + std::to_string(week + 1) + tr("", " 周", " 週", "週");
        if (panel.page == Page::Used && rules.used && !rules.weeks.count(week) && !editor.stock_.count(week)) {
            title(wk);
            note(tr("This week uses the disc schedule. Open it to edit the cars in each lot.",
                    "本周沿用原盘轮换表，点击进入即可自定义各二手车场车辆。",
                    "本週沿用原碟輪換表，點擊進入即可自訂各二手車場車輛。",
                    "今週はディスク基準です。開くと各売場を編集できます。"));
            break;
        }
        const auto& stock = editor.week_stock(week);
        if (!view.key.empty()) {
            const int slot = std::atoi(view.key.c_str());
            const auto offer = std::find_if(stock.begin(), stock.end(), [&](const auto& o) { return o.slot == slot; });
            if (offer != stock.end()) {
                show_car(offer->car, offer->paint);
                fact(tr("Week", "所属周次", "所屬週次", "週"), std::to_string(week + 1));
                fact(tr("Price", "售价", "售價", "価格"), offer->price ? credits(*offer->price) : tr("Disc price", "原盘价格", "原碟價格", "ディスク価格"));
                fact(tr("Mileage", "里程", "里程", "走行距離"), offer->km ? std::to_string(*offer->km) + " km" : tr("Disc mileage", "原盘里程", "原碟里程", "ディスク距離"));
                conditions(offer->gate);
            }
        } else {
            title(wk);
            int lot = 0;
            for (const auto* name : {tr("Historic", "经典老爷车场", "經典老爺車場", "ヒストリック"),
                                     tr("Early 1990s", "90 年代前期二手车", "90 年代前期二手車", "90年代前半"),
                                     tr("Late 1990s", "90 年代后期二手车", "90 年代後期二手車", "90年代後半")}) {
                fact(name, tr_count(size_t(std::count_if(stock.begin(), stock.end(), [lot](const auto& o) { return o.lot == lot; })), "car", "cars", "台车", "台車", "台"));
                ++lot;
            }
        }
        break;
    }
    default: break;
    }
}

void Creator::Details::campaign() {
    const auto& c = *editor.career_;
    const auto& rules = c.rules;
    const auto& m = c.manifest;
    switch (view.page) {
    case Page::Progression:
    case Page::Licenses:
    case Page::Missions: {
        if (panel.page == Page::Overview) {
            title(tr("New game", "新档开局设定", "新檔開局設定", "ニューゲーム"));
            fact(tr("Starting credits", "初始资金", "初始資金", "初期所持金"), rules.credits ? credits(*rules.credits) : tr("Disc amount", "原盘默认金额", "原碟預設金額", "ディスク基準"));
            fact(tr("Garage", "初始车库", "初始車庫", "初期ガレージ"), rules.disc_garage ? tr("Disc cars", "原盘初始车", "原碟初始車", "ディスク基準") : tr("Empty", "空车库", "空車庫", "空"));
            rule();
        } else if (panel.page == Page::Progression) {
            title(rules.disc ? tr("Disc rules", "原盘解锁规则", "原碟解鎖規則", "ディスク基準") : tr("Open progression", "自由开放模式", "自由開放模式", "オープン進行"));
            note(rules.disc ? tr("GT Mode uses the disc's unlock requirements unless you change them.",
                                 "除非手动修改，GT 生涯模式将沿用原盘的赛事与大厅解锁条件。",
                                 "除非手動修改，GT 生涯模式將沿用原碟的賽事與大廳解鎖條件。",
                                 "変更しない限りディスク本来の解放条件を使用します。")
                            : tr("Halls start unlocked. Set requirements on a hall or event to restrict entry.",
                                 "开局所有大厅默认开放；可单独为指定大厅或赛事添加准入条件。",
                                 "開局所有大廳預設開放；可單獨為指定大廳或賽事新增准入條件。",
                                 "全ホール初期開放。必要に応じて個別条件を設定できます。"));
            rule();
        }
        size_t races = 0, titles = 0;
        for (const auto& e : c.events) if (!e.optional) races += e.rounds.size(), titles += e.def.championship;
        title(tr("Required for completion", "100% 完成度必修统计", "100% 完成度必修統計", "100%達成に必要な項目"));
        fact(tr("Race wins", "单场冠军数", "單場冠軍數", "レース勝利数"), std::to_string(races));
        fact(tr("Championship titles", "锦标赛总冠军", "錦標賽總冠軍", "総合優勝数"), std::to_string(titles));
        fact(tr("License categories", "必修驾照等级", "必修駕照等級", "必須ライセンス"), std::to_string(rules.required_licenses.size()));
        fact(tr("Driving missions", "必修驾驶任务", "必修駕駛任務", "必須ミッション"), std::to_string(rules.required_missions.size()));
        if (panel.page == Page::Overview) {
            rule();
            fact(tr("Milestone rewards", "里程碑奖车", "里程碑獎車", "達成報酬"), editor.milestone_count());
        }
        if (panel.page == Page::Licenses || panel.page == Page::Missions)
            note(tr("Optional activities are available in GT Mode but do not count toward 100% completion.",
                    "选修项目在 GT 模式中仍可游玩，但不计入 100% 完成度统计。",
                    "選修項目在 GT 模式中仍可遊玩，但不計入 100% 完成度統計。",
                    "任意項目はプレイ可能ですが100%達成率には含まれません。"));
        if (rules.ending) {
            rule();
            heading(tr("Ending", "通关结局", "通關結局", "エンディング"));
            if (rules.finish.empty()) note(tr("Reach 100% completion.", "完成度达到 100% 时播放结局。", "完成度達到 100% 時播放結局。", "達成率100%で再生。"));
            else conditions(rules.finish);
        }
        break;
    }
    case Page::Reward: {
        const auto reward = std::find_if(rules.rewards.begin(), rules.rewards.end(), [&](const auto& r) { return r.id == view.id; });
        if (reward != rules.rewards.end()) {
            show_car(reward->car, reward->paint);
            if (c.bonus_event(*reward)) note(tr("The winner receives this car in addition to the event prize.", "夺冠后将在原赛事奖品之外额外获得此车。", "奪冠後將在原賽事獎品之外額外獲得此車。", "通常の賞品に加えてこの車を獲得します。"));
            fact(tr("Frequency", "获取频率", "取得頻率", "獲得頻度"), reward->repeat ? tr("Repeat", "可重复", "可重複", "繰り返し") : tr("Once", "仅一次", "僅一次", "1回のみ"));
            if (reward->gate.empty()) note(tr("Choose Requirements to set the goal for this car.", "点击「获取条件」设置赢得此车的达成目标。", "點擊「取得條件」設定贏得此車的達成目標。", "「獲得条件」から目標を設定してください。"));
            else conditions(reward->gate);
        }
        break;
    }
    case Page::Milestones: {
        const auto& awards = c.catalog->awards;
        const auto source = std::find_if(awards.begin(), awards.end(), [&](const auto& a) { return a.id == view.id; });
        if (source != awards.end()) {
            const auto a = rules.apply_changes(*source);
            if (!a.removed()) show_car(a.content, a.paint());
            heading(view.key);
            if (a.removed()) note(tr("This reward has been removed.", "该里程碑奖车已被移除。", "該里程碑獎車已被移除。", "この報酬は削除されています。"));
            else if (!rules.includes(a)) {
                if (a.kind.starts_with("mission_")) note(tr("Enable every mission in this group to offer this reward.", "启用该组全部驾驶任务后即可生效。", "啟用該組全部駕駛任務後即可生效。", "このグループの全ミッションを有効にすると解放されます。"));
                else if (a.kind == "license" || a.kind == "all_gold" || a.kind == "all_silver") note(tr("Enable this license to offer this reward.", "启用对应驾照考试后即可生效。", "啟用對應駕照考試後即可生效。", "対応ライセンスを有効にすると解放されます。"));
                else note(tr("Open progression leaves this reward off. Choose a car to enable it.", "自由开放模式下此奖励默认关闭，重新选车即可启用。", "自由開放模式下此獎勵預設關閉，重新選車即可啟用。", "オープン進行では無効です。車種を選ぶと有効になります。"));
            }
            if (rules.award_changes.count(a.id)) fact(tr("Disc car", "原盘奖车", "原碟獎車", "元の報酬車"), editor.cars_->name(source->content));
        } else {
            title(tr("Milestone rewards", "里程碑奖车", "里程碑獎車", "達成報酬"));
            note(tr("Award cars for licenses, driving missions and campaign progress.", "为考取驾照、完成驾驶任务与达成特定完成度颁发的奖品车。", "為考取駕照、完成駕駛任務與達成特定完成度頒發的獎品車。", "ライセンス・ミッション・達成率の報酬車を設定します。"));
            const auto counts = c.milestone_counts();
            fact(tr("Disc rewards changed", "已修改原盘奖车", "已修改原碟獎車", "変更済み原報酬"), std::to_string(counts.changed));
            fact(tr("Custom rewards", "新增自定义奖车", "新增自訂獎車", "カスタム報酬"), std::to_string(counts.custom));
            rule();
            heading(tr("Event prizes", "单赛事奖品", "單賽事獎品", "イベント賞品"));
            note(tr("For race payouts and prize cars, open an event under Events and select Prizes.", "如需修改单场赛事的奖金与奖品车，请进入「赛事大厅」选择对应赛事。", "如需修改單場賽事的獎金與獎品車，請進入「賽事大廳」選擇對應賽事。", "レース賞金・報酬車は「イベント」から個別設定してください。"));
        }
        break;
    }
    case Page::Gate:
        title(panel.id.empty() ? editor.pages_[editor.pages_.size() - 2].title : panel.id);
        heading(panel.title);
        if (editor.gate_.empty())
            note(editor.gate_section_ == "ending" ? tr("The campaign ends at 100% completion.", "达成 100% 完成度即通关。", "達成 100% 完成度即通關。", "達成率100%でエンディング。")
                 : editor.gate_section_.starts_with("reward:") ? tr("Add a condition to earn this car.", "添加达成条件后即可作为奖品车发放。", "新增達成條件後即可作為獎品車發放。", "獲得条件を追加してください。")
                                                               : tr("No extra requirements.", "无额外限制条件。", "無額外限制條件。", "追加条件なし。"));
        else conditions(editor.gate_);
        break;
    case Page::Pick:
    case Page::Sources:
        title(editor.pages_[editor.pages_.size() - 2].title);
        heading(panel.title);
        if (panel.page == Page::Sources) note(tr("Changes to an event here only affect this campaign.", "在此对赛事进行的修改仅影响当前生涯方案。", "在此對賽事進行的修改僅影響目前生涯方案。", "ここでの変更はこのキャンペーンのみに適用されます。"));
        else if (panel.rows.selected >= 0 && size_t(panel.rows.selected) < panel.rows.rows.size()) note(panel.rows.rows[size_t(panel.rows.selected)].label);
        break;
    case Page::Check:
        title(c.playable() ? tr("Ready to play", "检查通过，可正常游玩", "檢查通過，可正常遊玩", "プレイ可能") : tr("Campaign needs attention", "存在待修复问题", "存在待修復問題", "修正が必要です"));
        if (!c.notices.empty()) note(c.notices.front().message);
        else note(tr("The check looks for missing events, cars and requirements that players cannot meet.", "自动检测缺失赛事、缺失车辆以及无法达成的解锁死锁。", "自動檢測缺失賽事、缺失車輛以及無法達成的解鎖死鎖。", "不足イベント・車種や達成不可能な条件を自動チェックします。"));
        break;
    case Page::Summary:
        title(tr("Changes from the disc", "相较原盘的改动统计", "相較原碟的改動統計", "ディスクとの差分"));
        note(tr("Choose an event or dealer to edit it. Select a removed item to restore it.", "选中赛事或车行可直接编辑；选中已移除项可一键恢复。", "選中賽事或車行可直接編輯；選中已移除項可一鍵恢復。", "項目を選ぶと編集、削除項目は復元できます。"));
        fact(tr("Original events", "原盘赛事数", "原碟賽事數", "元イベント数"), std::to_string(editor.catalog_->events.size()));
        fact(tr("Campaign events", "当前生涯赛事数", "目前生涯賽事數", "現在のイベント数"), std::to_string(c.events.size()));
        fact(tr("Original stock lists", "原盘车行列表数", "原碟車行列表數", "元ディーラー数"), std::to_string(editor.catalog_->stock.size()));
        fact(tr("Campaign stock lists", "当前车行列表数", "目前車行列表數", "現在のディーラー数"), std::to_string(c.dealers.size()));
        break;
    default:
        title(m.name);
        if (view.id == "test")
            note(tr("Start GT Mode with a temporary save. Exit the game to return to the editor. Your regular saves stay unchanged.",
                    "使用临时存档直接试玩当前生涯，退出后返回编辑器，完全不影响你的正式存档。",
                    "使用暫存存檔直接試玩目前生涯，退出後返回編輯器，完全不影響你的正式存檔。",
                    "一時セーブでテストプレイします。通常セーブには影響しません。"));
        else if (view.id == "export")
            note(tr("The ZIP contains this campaign. Players install required mods and campaigns separately.",
                    "导出的 ZIP 包含本生涯方案本身；若依赖其他 Mod，玩家需一并安装。",
                    "匯出的 ZIP 包含本生涯方案本身；若依賴其他 Mod，玩家需一併安裝。",
                    "このキャンペーンをZIP出力します。依存Modは別途導入が必要です。"));
        else {
            if (!m.description.empty()) note(m.description);
            fact(tr("Campaign ID", "生涯 ID", "生涯 ID", "キャンペーンID"), m.id);
            fact(tr("Save version", "存档版本", "存檔版本", "セーブバージョン"), std::to_string(m.save_version));
        }
        rule();
        heading(tr("Requirements", "依赖项", "依賴項", "依存関係"));
        requirements(m);
        break;
    }
}

void Creator::draw_details(Panel& p, Ui& ui, gt3r::UiRect area) {
    gt3r::MenuClip clip(ui, area);
    ui.fill(area.x, area.y, area.w, area.h, ui.palette().dark);
    Details d(*this, p, ui, area);
    switch (preview_.page) {
    case Page::List: case Page::Create: d.setup(); break;
    case Page::Hall: case Page::Halls: d.hall(); break;
    case Page::Event: case Page::Round: case Page::Overrides: d.event(); break;
    case Page::Dealers: case Page::Dealer: case Page::Offer:
    case Page::Used: case Page::Week: case Page::UsedOffer: d.stock(); break;
    default: d.campaign(); break;
    }
    p.details.layout(area, d.y - d.top + 24, 25);
    p.details.draw(ui);
}

} // namespace gt4r::campaign
