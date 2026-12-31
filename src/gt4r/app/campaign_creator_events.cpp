#include "gt4r/app/campaign_creator.h"
#include "gt4r/app/screen_campaign_creator.h"

#include "game/data/mod_events.h"
#include "gt4r/formats/db/mod_events.h"
#include "gt4r/formats/db/mod_makers.h"
#include "gt4r/formats/db/specdb.h"
#include "gt4r/save/host_files.h"
#include "vfs/vfs.h"

#include <algorithm>

namespace gt4r::campaign {

std::string Creator::hall_name(const std::string& id) const {
    if (id.starts_with("dealer:")) {
        const auto it = makers_.find(id.substr(7));
        return (it == makers_.end() ? display_name(id.substr(7)) : it->second) + tr(" one-make", " 品牌单一赛", " 品牌單一賽", " ワンメイク");
    }
    const auto* hall = catalog_->hall(id);
    return hall && can_show(hall->title) && !hall->title.empty() ? hall->title : db::mod_event_destination(id);
}

Options Creator::halls(bool all) const {
    Options result;
    std::set<std::string> seen;
    auto add = [&](const std::string& id) {
        if (!all && std::none_of(career_->events.begin(), career_->events.end(), [&](const auto& e) { return e.hall == id; })) return;
        if (seen.insert(id).second) result.emplace_back(id, hall_name(id));
    };
    for (const auto& h : catalog_->halls) add(h.id);
    for (const auto& e : career_->events) add(e.hall);
    if (all) {
        for (const auto& counter : catalog_->stock)
            if (counter.page != "complete") add("dealer:" + counter.maker);
        for (const auto& maker : app_.db()->mod_makers().makers()) add("dealer:" + maker.key);
    }
    return result;
}

Options Creator::events() const {
    Options result;
    for (const auto& e : career_->events) result.emplace_back(e.id, e.title(*catalog_) + "    " + e.id);
    return result;
}

int Creator::next_order(const std::string& hall) const {
    int pos = 0;
    for (const auto& e : career_->events) if (e.hall == hall) pos = std::max(pos, e.order);
    return std::min(1000000, pos + 10);
}

void Creator::add_event(const std::string& hall, const std::string& source, const std::string& key) {
    auto id = unique_id(*draft_, "events", key);
    if (career_->event(id)) id = unique_id(*draft_, "events", id + "_copy");
    const auto path = "events/" + id + ".ini";
    int order = next_order(hall);
    if (pages_.back().page == Page::Summary) {
        int original = 0;
        for (const auto& e : catalog_->events) {
            if (e.hall != hall) continue;
            original += 10;
            if (e.placement == key) { order = original; break; }
        }
    }
    Draft::Edit changes{{path, event_reference(id, source, hall, order)}};
    if (apply(std::move(changes))) {
        if (pages_.back().page == Page::Sources) back();
        if (pages_.back().page == Page::Hall) pages_.back().focus_id = id;
        say(std::string(tr("Event added to ", "赛事已添加至 ", "賽事已新增至 ", "イベントを追加しました: ")) + hall_name(hall) + tr(".", "。", "。", ""));
    }
}

void Creator::source_list(PageRows& r, const std::string& hall) {
    button(r, tr("From this disc", "从当前光盘添加", "從目前光碟新增", "このディスクから追加"), catalog_->disc.key,
           tr("choose an original event", "选择原盘内置赛事", "選擇原碟內建賽事", "元のイベントを選択"), [this, hall] {
        Options options;
        for (const auto& e : catalog_->events) {
            auto title = e.title + (e.level.empty() ? "" : "    " + e.level) + "    " + hall_name(e.hall);
            options.emplace_back(e.placement, std::move(title));
        }
        choose(tr("Disc events", "原盘赛事列表", "原碟賽事列表", "ディスクイベント"), std::move(options), [this, hall](const auto& id) {
            for (const auto& e : catalog_->events)
                if (e.placement == id) return add_event(hall, "disc:" + e.code, id);
        });
    });
    button(r, tr("From a mod", "从已安装 Mod 添加", "從已安裝 Mod 新增", "Modから追加"),
           tr("Installed events", "已启用 Mod 赛事", "已啟用 Mod 賽事", "導入済みイベント"),
           tr("Choose an event from an enabled mod", "引用已启用 Mod 中的自定义赛事", "引用已啟用 Mod 中的自訂賽事", "有効なModのイベントを選択"), [this, hall] {
        Options options;
        for (const auto& mod : app_.vfs()->mods()) {
            if (!mod.active()) continue;
            for (const auto& e : db::read_mod_event_folder(mod.root))
                options.emplace_back(mod.id + "/" + e.id, e.title + "    " + mod.name);
        }
        choose(tr("Mod events", "Mod 赛事列表", "Mod 賽事列表", "Modイベント"), std::move(options), [this, hall](const auto& id) {
            add_event(hall, "mod:" + id, id.substr(id.find('/') + 1));
        });
    });
    button(r, tr("From this campaign", "从本生涯方案复用", "從本生涯方案複用", "このキャンペーンから再利用"),
           tr("Custom events", "自定义赛事", "自訂賽事", "カスタムイベント"),
           tr("Reuse an event you created here", "复用在此方案内新建的自定义赛事", "複用在此方案內新建的自訂賽事", "作成したカスタムイベントを再利用"), [this, hall] {
        Options options;
        for (const auto& file : host::entries(draft_->manifest.root + "/definitions")) {
            if (file.dir || !file.name.ends_with(".ini")) continue;
            const auto key = file.name.substr(0, file.name.size() - 4);
            const auto doc = draft_->open("definitions/" + file.name);
            options.emplace_back(key, doc.get("event", "title").value_or(key));
        }
        choose(tr("Custom events", "自定义赛事", "自訂賽事", "カスタムイベント"), std::move(options), [this, hall](const auto& id) { add_event(hall, "local:" + id, id); });
    });
}

void Creator::event_position(PageRows& r, const Event& event) {
    std::vector<std::string> names, files;
    size_t current = 0;
    for (const auto& e : career_->events) {
        if (event.hall != e.hall) continue;
        if (e.id == event.id) current = files.size();
        files.push_back(e.file);
        names.push_back(std::to_string(files.size()));
    }
    if (files.size() < 2) return;
    r.choice(tr("Position in hall", "大厅内排序位置", "大廳內排序位置", "ホール内の並び順"), names, current, [this, current, files = std::move(files)](size_t pos) mutable {
        if (pos == current || pos >= files.size()) return;
        auto moved = files[current];
        files.erase(files.begin() + long(current));
        files.insert(files.begin() + long(pos), moved);
        Draft::Edit batch;
        for (size_t i = 0; i < files.size(); ++i) {
            auto doc = draft_->open(files[i]);
            const auto order = std::to_string((i + 1) * 10);
            if (doc.get("event", "order") == order) continue;
            doc.set("event", "order", order);
            batch[files[i]] = doc.serialize();
        }
        apply(std::move(batch));
    });
}

void Creator::edit_event(const std::string& id, EventAction action) {
    const auto* entry = career_->event(id);
    if (!entry) return;
    auto edit = EventEdit::existing(draft_, *entry, *career_, *app_.db(), action == EventAction::Shared);
    app_.push(make_campaign_event_screen(app_, std::move(edit), action == EventAction::Prizes));
    returning_ = true;
}

std::string Creator::prize_name(const Event& event) const {
    const auto cars = career_->prize_cars(event);
    if (cars.empty()) return tr("No prize car", "无奖品车", "無獎品車", "プレゼントカーなし");
    if (cars.size() == 1) return cars_->name(cars.front().car);
    return tr_count(cars.size(), "car in draw", "cars in draw", "台随机抽取奖车", "台隨機抽取獎車", "台から抽選");
}

void Creator::event_changes(PageRows& r, const Event& event) {
    const auto keep = [](const std::string& k) {
        return k == "id" || k == "source" || k == "hall" || k == "order" || k == "optional" ||
               k == "repeat" || k == "require" || k.starts_with("requires_");
    };
    const auto& file = event.file;
    const auto& doc = document(file);
    for (const auto& section : doc.sections()) {
        if (section.name == "prize") continue;
        std::string label = display_name(section.name), race, pool = section.name;
        for (size_t i = 0; i < event.rounds.size(); ++i)
            if (section.name == "race:" + event.rounds[i].id) {
                label = std::string(tr("Race ", "第 ", "第 ", "レース ")) + std::to_string(i + 1) + tr("", " 场", " 場", "");
                pool = "race" + std::to_string(i + 1);
                race = event.rounds[i].id;
                break;
            }
        for (const auto& [k, v] : section.entries) {
            if (section.name == "event" && (keep(k) || (k == "prize_paint" && doc.get("event", "prize_car")))) continue;
            const bool car = section.name == "event" && (k == "prize_cars" || k == "prize_car");
            auto name = std::string(tr("Reset ", "重置 ", "重設 ", "リセット: ")) + label + "  /  " + display_name(k);
            auto value = v.empty() ? std::string(tr("Cleared", "已清空", "已清空", "クリア済み")) : v;
            if (car) name = tr("Reset prize car", "重置奖品车", "重設獎品車", "プレゼントカーをリセット"), value = prize_name(event);
            if (k == "prizes") {
                name = race.empty() ? std::string(tr("Reset event prize money", "重置赛事奖金", "重設賽事獎金", "賞金をリセット"))
                                    : std::string(tr("Reset ", "重置 ", "重設 ", "リセット: ")) + label + tr(" prize money", " 奖金", " 獎金", " 賞金");
                value = credits(std::strtoul(v.c_str(), nullptr, 10)) + tr(" for 1st", "（冠军）", "（冠軍）", " (1位)");
            }
            button(r, name, value, tr("Restore original value", "恢复为原始设定", "恢復為原始設定", "元の値に戻す"), [this, file, s = section.name, k, pool] {
                auto doc = draft_->open(file);
                doc.remove(s, k);
                if (k == "prize_car") doc.remove(s, "prize_paint");
                if (k == "opponents") {
                    clear_pool_paints(doc, pool);
                    clear_pool_paints(doc, s);
                }
                if (const auto* section = doc.find(s); section && section->entries.empty()) remove_section(doc, s);
                write(file, doc);
            });
            if (focused(r) && !race.empty()) preview_ = {Page::Round, event.id, race};
            if (focused(r) && car) preview_ = {Page::Event, event.id, "prizes"};
        }
    }
    if (!r.rows.empty())
        button(r, tr("Reset all event settings", "重置该赛事全部改动", "重設該賽事全部改動", "イベント設定をすべてリセット"), "",
               tr("Keep event order and unlocks", "保留排序位置与解锁条件", "保留排序位置與解鎖條件", "並び順と解放条件は維持"), [this, file, keep] {
            auto doc = draft_->open(file);
            std::erase_if(doc.sections(), [](const auto& s) { return s.name != "event" && s.name != "prize"; });
            std::erase_if(doc.get_or_add("event").entries, [&](const auto& pair) { return !keep(pair.first); });
            write(file, doc);
        });
    if (const auto* a = career_->disc_prize(event); a && career_->rules.award_changes.count(a->id)) {
        // A win override in progression.ini can supply several copies of the
        // same event. Reset only this copy when another ticket depends on it.
        const auto& progress = document(kProgress);
        const bool shared = progress.get("progression", "source") ||
            std::any_of(career_->events.begin(), career_->events.end(), [&](const auto& other) {
                return other.id != event.id && (other.original == event.original || other.inherits_prize(*a));
            });
        r.info(tr("Campaign prize", "生涯奖品车", "生涯獎品車", "キャンペーン報酬"), prize_name(event));
        button(r, tr("Restore disc prize", "恢复原盘奖品车", "恢復原碟獎品車", "ディスク報酬に戻す"), cars_->name(a->content),
               tr("Restore the disc prize for this event only", "仅恢复本场赛事的原盘奖品车", "僅恢復本場賽事的原碟獎品車", "このイベントのみ元の報酬に戻す"), [this, file, a = *a, shared] {
            if (!shared) set(kProgress, "awards", a.id, std::nullopt);
            else set(file, "event", "prize_cars", a.content + (a.paint() < 0 ? "" : ":" + std::to_string(a.paint())));
        });
    }
    for (const auto& reward : career_->rules.rewards)
        if (career_->bonus_event(reward) == &event) reward_row(r, reward, tr("Bonus car", "附加奖品车", "附加獎品車", "ボーナスカー"));
    if (r.rows.empty()) r.info(tr("No changes", "暂无修改", "暫無修改", "変更なし"), tr("Using original event settings", "当前使用原盘默认设定", "目前使用原碟預設設定", "元の設定を使用中"));
    undo(r);
}

Creator::RaceLength Creator::race_length(const Event& event, const DiscEvent* base, size_t index) {
    // A disc reference only stores the race length when the author changes it.
    const auto section = "race" + std::to_string(index + 1);
    if (base && index < base->rounds.size() && !event.sets(section, "laps") && !event.sets(section, "time_limit"))
        return {base->rounds[index].laps, base->rounds[index].minutes};
    return {event.def.races[index].laps, event.def.limits.time_limit(index)};
}

void Creator::event_pages(Panel& p) {
    auto& r = p.rows;
    const auto& c = *career_;
    if (p.page == Page::Halls) {
        // The race settings for every event ([races] in progression.ini); a placement's own value comes first.
        const RaceDefaults& d = c.rules.races;
        const auto races = [this](const char* key) {
            return [this, key](const std::string& value) {
                // (a campaign built on another writes "default" to drop the parent's setting)
                const bool child = document(kProgress).get("progression", "source").has_value();
                set(kProgress, "races", key, !value.empty() ? std::optional(value) : child ? std::optional<std::string>("default") : std::nullopt);
            };
        };
        const Options own{{"", tr("Event's own", "按赛事各自设定", "依賽事各自設定", "イベント準拠")}};
        r.heading(tr("All races", "全局比赛覆盖设置", "全域比賽覆蓋設定", "全レース共通設定"));
        Options cars = own, places = own, laps = own, scales = own;
        for (int n = 1; n <= db::mod_race_opponent_room(false); ++n) cars.emplace_back(std::to_string(n), std::to_string(n));
        for (int n = 1; n <= db::mod_race_opponent_room(false) + 1; ++n) {
            if (ui_lang() == UiLang::En) {
                const int tens = n % 100 / 10, ones = n % 10;
                const char* th = tens == 1 || ones > 3 || ones == 0 ? "th" : ones == 1 ? "st" : ones == 2 ? "nd" : "rd";
                places.emplace_back(std::to_string(n), n == 1 ? "Pole" : std::to_string(n) + th);
            } else {
                places.emplace_back(std::to_string(n), n == 1 ? tr("Pole", "杆位 (第1位)", "桿位 (第1位)", "ポール (1位)")
                                                              : std::string(tr("", "第 ", "第 ", "")) + std::to_string(n) + tr("", " 位发车", " 位發車", "位スタート"));
            }
        }
        for (int n = 2; n <= 8; ++n) laps.emplace_back(std::to_string(n) + "x", std::to_string(n) + "x");
        for (int n : {1, 2, 4}) scales.emplace_back(gt3r::data::mod_event_scale_key(n), gt3r::data::mod_event_scale_key(n));
        r.pick(tr("Opponents", "对手数量", "對手數量", "ライバル車数"), cars, d.cars >= 0 ? std::to_string(d.cars) : "", races("cars"));
        r.pick(tr("Starting place", "发车顺位", "發車順位", "グリッド順位"), places, d.place > 0 ? std::to_string(d.place) : "", races("place"));
        r.pick(tr("Laps", "圈数倍率", "圈數倍率", "周回数倍率"), laps, d.laps > 1 ? std::to_string(d.laps) + "x" : "", races("laps_scale"));
        r.pick(tr("Tire wear", "轮胎损耗倍率", "輪胎損耗倍率", "タイヤ摩耗倍率"), scales, d.tire_wear ? gt3r::data::mod_event_scale_key(d.tire_wear) : "", races("tire_wear_scale"));
        r.pick(tr("Fuel usage", "燃油消耗倍率", "燃油消耗倍率", "燃料消費倍率"), scales, d.fuel_usage ? gt3r::data::mod_event_scale_key(d.fuel_usage) : "", races("fuel_usage_scale"));
        r.heading(tr("Halls", "各大赛事大厅", "各大賽事大廳", "レースホール"));
        bool dealers = false;
        std::map<std::string, int> count;
        for (const auto& e : c.events) ++count[e.hall];
        for (const auto& [id, name] : halls()) {
            if (!dealers && id.starts_with("dealer:")) {
                dealers = true;
                r.heading(tr("One-make races", "厂商单一车型赛", "廠商單一車型賽", "ワンメイクレース"));
                button(r, tr("Choose a dealer", "选择品牌厂商", "選擇品牌廠商", "メーカーを選択"), "",
                       tr("add one-make events", "添加品牌单一赛事", "新增品牌單一賽事", "ワンメイクを追加"), [this] {
                    auto choices = halls();
                    std::erase_if(choices, [](const auto& row) { return !row.first.starts_with("dealer:"); });
                    choose(tr("One-make races", "厂商单一车型赛", "廠商單一車型賽", "ワンメイクレース"), std::move(choices), [this](const auto& maker) { open(Page::Hall, hall_name(maker), maker); });
                });
            }
            if (id.starts_with("dealer:") && !count[id]) continue;
            button(r, name, count[id] ? tr_count(size_t(count[id]), "event", "events", "场赛事", "場賽事", "イベント") : std::string(tr("Empty", "空大厅", "空大廳", "空")),
                   tr("Edit events in this hall", "管理此大厅下的赛事", "管理此大廳下的賽事", "このホールのイベントを編集"), [this, id, name] { open(Page::Hall, name, id); });
            if (focused(r)) preview_ = {Page::Hall, id};
        }
        return;
    }
    if (p.page == Page::Sources) return source_list(r, p.id);
    if (p.page == Page::Hall) {
        const auto& hall = p.id;
        r.heading(tr("Hall settings", "大厅设置", "大廳設定", "ホール設定"));
        button(r, tr("Add existing event", "添加已有赛事", "新增已有賽事", "既存イベントを追加"), "",
               tr("Choose an event from the disc, a mod or this campaign", "从原盘、Mod 或本方案中引入赛事", "從原碟、Mod 或本方案中引入賽事", "ディスク・Mod・本キャンペーンから選択"),
               [this, hall] { open(Page::Sources, tr("Add existing event", "添加已有赛事", "新增已有賽事", "既存イベントを追加"), hall); });
        button(r, tr("Create new event", "新建自定义赛事", "新建自訂賽事", "新規イベント作成"), "",
               tr("Open Event creator", "打开赛事编辑器从零创建", "開啟賽事編輯器從零建立", "イベント作成を開く"), [this, hall] {
            auto edit = EventEdit::fresh(draft_, hall, next_order(hall));
            pages_.back().focus_id = edit.id;
            app_.push(make_campaign_event_screen(app_, std::move(edit)));
            returning_ = true;
        });
        const auto gate = c.rules.halls.find(hall);
        condition(r, tr("Hall requirements", "大厅解锁条件", "大廳解鎖條件", "ホール解放条件"), kProgress, "hall:" + hall, gate == c.rules.halls.end() ? Gate{} : gate->second);
        r.heading(tr("Event order", "赛事列表与顺序", "賽事列表與順序", "イベント順序"));
        int pos = 0;
        for (const auto& e : c.events) {
            if (e.hall != hall) continue;
            const auto title = e.title(*catalog_);
            const auto level = e.def.level.empty() ? "" : "  " + e.def.level;
            button(r, std::to_string(++pos) + ". " + title + level,
                   e.optional ? std::string(tr("Optional", "选修", "選修", "任意"))
                   : e.def.championship ? std::string(tr("Championship", "锦标赛", "錦標賽", "チャンピオンシップ"))
                                        : tr_count(e.rounds.size(), "race", "races", "场比赛", "場比賽", "戦"),
                   tr("Edit event", "编辑赛事", "編輯賽事", "イベント編集"), [this, id = e.id, title] { open(Page::Event, title, id); });
            if (r.selected < 0 || p.focus_id == e.id) p.focus_last();
            if (focused(r)) preview_ = {Page::Event, e.id};
        }
        if (!pos) r.info(tr("Empty hall", "暂无赛事", "暫無賽事", "空ホール"), tr("Hidden in GT Mode", "将在 GT 生涯模式中隐藏", "將在 GT 生涯模式中隱藏", "GTモードで非表示"));
        undo(r);
        return;
    }
    const auto* e = c.event(p.id);
    if (!e) {
        r.info(tr("Event unavailable", "赛事不可用", "賽事無法使用", "イベント利用不可"), p.id).bad = true;
        undo(r);
        return;
    }
    const auto id = e->id, file = e->file;
    if (p.page == Page::Overrides) return event_changes(r, *e);
    if (p.page == Page::Round) {
        const auto it = std::find_if(e->rounds.begin(), e->rounds.end(), [&](const auto& round) { return round.id == p.key; });
        if (it == e->rounds.end()) return;
        const auto index = size_t(it - e->rounds.begin());
        const auto section = "race:" + p.key;
        const auto* base = catalog_->event(e->original);
        const auto& round = e->def.races[index];
        r.heading(course_name(round.course));
        const auto sec = "race" + std::to_string(index + 1);
        const auto& original = document(file);
        const auto length = race_length(*e, base, index);
        const bool timed = length.minutes > 0;
        button(r, timed ? tr("Time limit", "比赛时长", "比賽時長", "制限時間") : tr("Laps", "比赛圈数", "比賽圈數", "周回数"),
               timed ? std::to_string(length.minutes) + tr(" min", " 分钟", " 分鐘", " 分") : std::to_string(length.laps),
               timed ? tr("Change the time limit in minutes", "修改耐力赛时长（分钟）", "修改耐力賽時長（分鐘）", "制限時間（分）を変更")
                     : tr("Change the lap count", "修改本场圈数", "修改本場圈數", "周回数を変更"), [this, file, section, length, timed] {
            number(timed ? tr("Time limit in minutes", "时长（分钟）", "時長（分鐘）", "制限時間（分）") : tr("Laps", "圈数", "圈數", "周回数"),
                   timed ? length.minutes : length.laps, 1,
                   timed ? gt3r::data::kModEventMaxTimeLimit : 99, [this, file, section, timed](int value) {
                auto doc = draft_->open(file);
                doc.set(section, timed ? "time_limit" : "laps", std::to_string(value));
                doc.remove(section, timed ? "laps" : "time_limit");
                write(file, doc);
            });
        });
        if (const auto* applied = e->defaults.find(sec); applied && !applied->entries.empty()) {
            std::vector<std::string> parts;
            for (const auto& [key, value] : applied->entries) {
                if (key == "cars") parts.push_back(value + tr(value == "1" ? " opponent" : " opponents", " 台对手", " 台對手", " 台"));
                else if (key == "place") parts.push_back(value == "1" ? tr("pole", "杆位", "桿位", "ポール") : std::string(tr("start ", "发车位 ", "發車位 ", "グリッド ")) + value);
                else if (key == "laps") parts.push_back(value + tr(" laps", " 圈", " 圈", " 周"));
                else if (key == "tire_wear_scale") parts.push_back(std::string(tr("tire wear ", "胎耗 ", "胎耗 ", "摩耗 ")) + value);
                else if (key == "fuel_usage_scale") parts.push_back(std::string(tr("fuel usage ", "油耗 ", "油耗 ", "燃費 ")) + value);
            }
            r.info(tr("All races", "全局覆盖生效中", "全域覆蓋生效中", "全レース設定"), join(parts));
        }
        auto payouts = e->def.prizes;
        if (base && index < base->rounds.size() && !e->overrides("event", "prizes")) {
            const auto& prizes = base->rounds[index].prizes;
            for (size_t i = 0; i < std::min(payouts.size(), prizes.size()); ++i) payouts[i] = 100 * prizes[i];
        }
        if (const auto local = e->changes.get(sec, "prizes")) {
            const auto list = values(*local);
            for (size_t i = 0; i < payouts.size(); ++i) payouts[i] = i < list.size() ? u32(std::strtoul(list[i].c_str(), nullptr, 10)) : 0;
        }
        r.heading(tr("Prize money", "各名次奖金", "各名次獎金", "賞金"));
        for (size_t place = 0; place < payouts.size(); ++place) {
            const std::string place_label = ui_lang() == UiLang::En
                ? std::to_string(place + 1) + (place == 0 ? "st" : place == 1 ? "nd" : place == 2 ? "rd" : "th") + " place"
                : std::string(tr("", "第 ", "第 ", "")) + std::to_string(place + 1) + tr("", " 名奖金", " 名獎金", "位賞金");
            button(r, place_label,
                   credits(payouts[place]), tr("Set prize in multiples of 100 Cr.", "输入 100 Cr. 的整数倍奖金", "輸入 100 Cr. 的整數倍獎金", "100 Cr.単位で入力"), [this, file, section, payouts, place] {
                number(tr("Prize in credits", "奖金（Cr.）", "獎金（Cr.）", "賞金 (Cr.)"), int(payouts[place]), 0, 6553500, [this, file, section, payouts, place](int amount) {
                    if (amount % 100) return say(tr("Choose a multiple of 100 credits.", "奖金须为 100 Cr. 的整数倍。", "獎金須為 100 Cr. 的整數倍。", "100の倍数で入力してください。"), true);
                    std::vector<std::string> list;
                    for (size_t i = 0; i < payouts.size(); ++i) list.push_back(std::to_string(i == place ? u32(amount) : payouts[i]));
                    set(file, section, "prizes", join(list));
                });
            });
        }
        if (const auto* changes = original.find(section); changes && !changes->entries.empty())
            button(r, tr("Reset this race", "重置本场比赛改动", "重設本場比賽改動", "このレースをリセット"), "",
                   tr("Restore original race settings", "恢复本场比赛原始设定", "恢復本場比賽原始設定", "元の設定に戻す"), [this, file, section, sec] {
                auto doc = draft_->open(file);
                remove_section(doc, section);
                clear_pool_paints(doc, section);
                clear_pool_paints(doc, sec);
                write(file, doc);
            });
        return;
    }
    p.title = e->title(*catalog_);
    r.heading(tr("Event settings", "赛事核心编辑", "賽事核心編輯", "イベント設定"));
    if (app_.ui().safe().w < 600) r.info(tr("Source", "来源", "來源", "ソース"), source_name(e->source));
    button(r, tr("Edit this event", "编辑赛事细节", "編輯賽事細節", "このイベントを編集"),
           tr("Cars, rules and races", "对手车池、赛制与赛道", "對手車池、賽制與賽道", "車種・ルール・コース"),
           tr("Open Event creator for this event only", "仅针对本场赛事打开编辑器", "僅針對本場賽事開啟編輯器", "このイベントのみ編集"), [this, id] { edit_event(id, EventAction::Edit); });
    if (e->source.starts_with("local:"))
        button(r, tr("Edit shared event", "编辑共享赛事定义", "編輯共用賽事定義", "共通定義を編集"),
               tr("All uses in this campaign", "同步影响所有引用", "同步影響所有引用", "すべての参照先に反映"),
               tr("Edit the original custom event", "修改原始自定义赛事模板", "修改原始自訂賽事範本", "元のカスタムイベントを編集"), [this, id] { edit_event(id, EventAction::Shared); });
    button(r, tr("Review and reset changes", "查看与重置改动", "查看與重設改動", "変更を確認・リセット"), "",
           tr("Restore individual event settings", "逐项查看并还原已改字段", "逐項查看並還原已改欄位", "項目ごとに元に戻す"),
           [this, id] { open(Page::Overrides, tr("Event changes", "赛事改动明细", "賽事改動明細", "変更内容"), id); });
    const auto first_prize_row = int(r.rows.size());
    auto& prizes = button(r, tr("Prizes", "奖金与奖品车", "獎金與獎品車", "賞金・プレゼントカー"), prize_name(*e),
                          tr("Edit prize money and prize cars", "修改夺冠奖金与奖品车", "修改奪冠獎金與獎品車", "賞金とプレゼントカーを編集"), [this, id] { edit_event(id, EventAction::Prizes); });
    prizes.other_hint = tr("Add bonus car", "添加附加奖车", "新增附加獎車", "ボーナス車を追加");
    prizes.other = [this, id] { next_ = [this, id] { add_reward(id); }; };
    condition(r, tr("Extra prize requirements", "奖品车额外条件", "獎品車額外條件", "追加の獲得条件"), file, "prize", e->prize_gate);
    r.choice(tr("Prize car frequency", "奖品车获取频率", "獎品車取得頻率", "プレゼントカー頻度"),
             {tr("Original", "原盘默认", "原碟預設", "元のまま"), tr("Once", "仅限一次", "僅限一次", "1回のみ"), tr("Every win", "每次夺冠均给", "每次奪冠均給", "優勝ごと")},
             !e->repeat_set ? 0 : e->repeat ? 2 : 1, [this, file](size_t i) {
        set(file, "event", "repeat", i ? std::optional<std::string>(i == 2 ? "yes" : "no") : std::nullopt);
    });
    if (r.selected >= first_prize_row && r.selected < int(r.rows.size())) preview_ = {Page::Event, id, "prizes"};
    for (const auto& reward : c.rules.rewards)
        if (c.bonus_event(reward) == e) reward_row(r, reward, tr("Bonus car", "附加奖品车", "附加獎品車", "ボーナスカー"));
    r.heading(tr("Location and requirements", "所在大厅与参赛条件", "所在大廳與參賽條件", "配置と参加条件"));
    button(r, tr("Hall", "所属赛事大厅", "所屬賽事大廳", "所属ホール"), hall_name(e->hall),
           tr("move without losing results", "移动至其他大厅（保留通关记录）", "移動至其他大廳（保留通關記錄）", "記録を保持したまま移動"), [this, file] {
        choose(tr("Move to hall", "移动至大厅", "移動至大廳", "移動先ホール"), halls(), [this, file](const auto& hall) {
            auto doc = draft_->open(file);
            doc.set("event", "hall", hall);
            doc.set("event", "order", std::to_string(next_order(hall)));
            if (write(file, doc)) back();
        });
    });
    event_position(r, *e);
    r.choice(tr("Completion", "完成度计入", "完成度計入", "達成率への算入"),
             {tr("Required", "计入 100% 必修", "計入 100% 必修", "必須"), tr("Optional", "选修（不计入）", "選修（不計入）", "任意")},
             size_t(e->optional), [this, file](size_t i) { set(file, "event", "optional", i ? "yes" : "no"); });
    condition(r, tr("Entry requirements", "赛事解锁条件", "賽事解鎖條件", "参加条件"), file, "event", e->gate);
    r.heading(tr("Race length and prize money", "各分站圈数与奖金", "各分站圈數與獎金", "各戦の周回数と賞金"));
    for (size_t i = 0; i < e->rounds.size(); ++i) {
        const auto& course = e->def.races[i].course;
        const auto title = std::string(tr("Race ", "第 ", "第 ", "レース ")) + std::to_string(i + 1) + tr("", " 场", " 場", "");
        button(r, title, course_name(course), tr("Edit race length and prize money", "修改该分站圈数与名次奖金", "修改該分站圈數與名次獎金", "周回数と賞金を編集"), [this, title, id, key = e->rounds[i].id] {
            open(Page::Round, title, id, key);
        });
        if (focused(r)) preview_ = {Page::Round, id, e->rounds[i].id};
    }
    r.heading(tr("Manage event", "赛事管理", "賽事管理", "イベント管理"));
    button(r, tr("Duplicate event", "复制该赛事", "複製該賽事", "イベントを複製"),
           tr("Separate results", "独立战绩记录", "獨立戰績記錄", "別枠として複製"),
           tr("Add a copy to this hall", "在当前大厅中生成一份副本", "在目前大廳中產生一份副本", "このホールにコピーを追加"), [this, id, file, hall = e->hall] {
        const auto copy = unique_id(*draft_, "events", id + "_copy");
        auto doc = draft_->open(file);
        doc.set("event", "id", copy);
        doc.set("event", "order", std::to_string(next_order(hall)));
        if (write("events/" + copy + ".ini", doc)) {
            pages_.back().id = copy;
            say(tr("Editing the duplicate. Results and awards are separate.", "正在编辑副本赛事，其成绩与奖励相互独立。", "正在編輯副本賽事，其成績與獎勵相互獨立。", "複製を編集中です。戦績と報酬は独立します。"));
        }
    });
    button(r, tr("Remove from campaign", "从生涯中移除", "從生涯中移除", "キャンペーンから削除"), "",
           tr("keep the source and saved results", "保留源定义与已有战绩", "保留源定義與已有戰績", "元データと戦績は保持"), [this, file, title = p.title] {
        question_.ask(tr("Remove event?", "确认移除该赛事？", "確認移除該賽事？", "イベントを削除しますか？"),
                      {title, tr("The source stays available.", "原始赛事模板不会被删除，随时可重新添加。", "原始賽事範本不會被刪除，隨時可重新新增。", "元データは残ります。")},
                      tr("Remove", "移除", "移除", "削除"), tr("Cancel", "取消", "取消", "キャンセル"), [this, file] {
            if (apply({{file, std::nullopt}})) back();
        });
    });
    undo(r);
}

} // namespace gt4r::campaign
