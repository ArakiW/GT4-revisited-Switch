#include "gt4r/app/campaign_creator.h"

#include "gt4r/formats/db/mod_makers.h"
#include "gt4r/formats/db/specdb.h"

#include <algorithm>

namespace gt4r::campaign {

std::string Creator::counter_name(const std::string& maker, const std::string& page) const {
    const auto it = makers_.find(maker);
    const std::string m = it == makers_.end() ? display_name(maker) : it->second;
    if (ui_lang() == UiLang::En) return m + "  /  " + display_name(page) + " cars";
    const char* p = page == "new"       ? tr("New cars", "新车展厅", "新車展廳", "新車")
                    : page == "legendary" ? tr("Legendary cars", "经典名车", "經典名車", "クラシック")
                    : page == "complete"  ? tr("Complete cars", "改装整车", "改裝整車", "コンプリートカー")
                                          : nullptr;
    return m + "  /  " + (p ? std::string(p) : display_name(page));
}

namespace {

std::vector<std::string> labels(const Dealer& d) {
    std::vector<std::string> list;
    for (const auto& o : d.cars) list.push_back(o.car);
    return list;
}

std::string asking_price(const CarCatalog& cars, const Offer& o) {
    if (o.price) return credits(*o.price);
    const auto* car = cars.find(o.car);
    return car ? credits(car->price) + tr(" (list)", "（原价）", "（原價）", "（定価）") : std::string(tr("List price", "原厂定价", "原廠定價", "定価"));
}

std::string week_name(int n) {
    if (ui_lang() == UiLang::En)
        return "Week " + std::to_string(n + 1) + "    Days " + std::to_string(7 * n + 1) + " to " + std::to_string(7 * n + 7);
    return std::string(tr("", "第 ", "第 ", "第")) + std::to_string(n + 1) +
           tr("", " 周    第 ", " 週    第 ", "週    ") + std::to_string(7 * n + 1) + "~" + std::to_string(7 * n + 7) +
           tr("", " 天", " 天", "日目");
}

std::string week_path(const Rules& rules, int n) {
    const auto it = rules.weeks.find(n);
    if (it != rules.weeks.end() && !it->second.file.empty()) return it->second.file;
    return "used/" + std::to_string(n) + ".ini";
}

std::vector<std::string> lot_names() {
    return {
        tr("Historic", "经典老爷车场", "經典老爺車場", "ヒストリック"),
        tr("Early 1990s", "90 年代前期二手车", "90 年代前期二手車", "90年代前半"),
        tr("Late 1990s", "90 年代后期二手车", "90 年代後期二手車", "90年代後半"),
    };
}

} // namespace

void Creator::add_dealer(std::string maker, std::string page, std::string source) {
    for (const auto& d : career_->dealers)
        if (d.maker == maker && d.page == page) return say(tr("This dealer already has that stock list.", "该品牌车行已存在此展厅列表。", "該品牌車行已存在此展廳列表。", "このディーラーには既にリストがあります。"), true);
    const auto id = unique_id(*draft_, "dealers", maker + "_" + page);
    const auto file = "dealers/" + id + ".ini";
    if (apply({{file, dealer_reference(id, source, maker, page)}})) open(Page::Dealer, counter_name(maker, page), id);
}

void Creator::list_cars(const Dealer& d, std::vector<std::string> cars) {
    auto doc = draft_->open(d.file);
    set_stock(doc, d, cars);
    write(d.file, doc);
}

void Creator::dealer(PageRows& r, const Dealer& d) {
    const auto file = d.file, id = d.id;
    auto& p = pages_.back();
    r.heading(tr("Dealer settings", "车行设置", "車行設定", "ディーラー設定"));
    button(r, tr("Add car", "添加在售车辆", "新增在售車輛", "車種を追加"), "", tr("choose a car", "选择车辆", "選擇車輛", "車種を選択"), [this, id] {
        car(tr("Add car", "添加车辆", "新增車輛", "車種を追加"), {}, [this, id](const PickedCar& c) {
            const auto* d = career_->dealer(id);
            if (!d) return;
            auto list = labels(*d);
            if (std::find(list.begin(), list.end(), c.label) != list.end()) return say(tr("That car is on this list.", "该车辆已在当前车行列表中。", "該車輛已在目前車行列表中。", "その車種は既にリストにあります。"), true);
            list.push_back(c.label);
            list_cars(*d, std::move(list));
            if (refresh_) pages_.back().focus_id = c.label;
        });
    });
    condition(r, tr("Stock requirements", "车行解锁条件", "車行解鎖條件", "解放条件"), file, "dealer", d.gate);
    button(r, tr("Reset stock", "重置库存列表", "重設庫存列表", "在庫をリセット"), "", tr("restore source cars, prices and unlocks", "恢复原盘在售车辆、价格与条件", "恢復原碟在售車輛、價格與條件", "元のラインナップと価格に戻す"), [this, file] {
        auto doc = draft_->open(file);
        for (const auto* key : {"cars", "add", "remove"}) doc.remove("dealer", key);
        std::erase_if(doc.sections(), [](const auto& s) { return s.name.starts_with("offer:"); });
        write(file, doc);
    });
    button(r, tr("Remove stock list", "移除该展厅列表", "移除該展廳列表", "リストを削除"), "", tr("Stop selling these cars", "不再销售此列表中的车辆", "不再銷售此列表中的車輛", "販売を停止する"), [this, file, title = counter_name(d.maker, d.page)] {
        question_.ask(tr("Remove stock list?", "确认移除该车行列表？", "確認移除該車行列表？", "リストを削除しますか？"),
                      {title, tr("Owned cars stay in the garage.", "玩家已拥有的车辆会保留在车库中。", "玩家已擁有的車輛會保留在車庫中。", "所有済みの車はガレージに残ります。")},
                      tr("Remove", "移除", "移除", "削除"), tr("Cancel", "取消", "取消", "キャンセル"), [this, file] {
            if (apply({{file, std::nullopt}})) back();
        });
    });
    r.heading(tr("Cars for sale", "在售车辆", "在售車輛", "販売車種"));
    if (d.cars.empty()) r.info(tr("No cars", "暂无车辆", "暫無車輛", "車種なし"), tr("Hidden in GT Mode", "将在 GT 生涯模式中隐藏", "將在 GT 生涯模式中隱藏", "GTモードで非表示"));
    for (const auto& o : d.cars) {
        const auto title = cars_->name(o.car);
        button(r, title, asking_price(*cars_, o), tr("Edit price, position and availability", "编辑价格、排序与购买条件", "編輯價格、排序與購買條件", "価格・並び順・条件を編集"), [this, id, title, label = o.car] {
            open(Page::Offer, title, id, label);
        });
        if (r.selected < 0 || p.focus_id == o.car) p.focus_last();
        if (focused(r)) preview_ = {Page::Offer, id, o.car};
    }
    undo(r);
}

void Creator::dealer_pages(Panel& p) {
    auto& r = p.rows;
    const auto& rules = career_->rules;
    const auto lots = lot_names();
    if (p.page == Page::Dealers) {
        button(r, tr("Weekly used cars", "每周二手车轮换", "每週二手車輪換", "週替わり中古車"),
               tr_count(rules.weeks.size(), "custom week", "custom weeks", "个自定义周", "個自訂週", "カスタム週"),
               tr("schedule sales in the three lots", "定制三大二手车场的每周在售车型", "自訂三大二手車場的每週在售車型", "3つの中古車場の週替わりを設定"), [this] {
            open(Page::Used, tr("Weekly used cars", "每周二手车轮换", "每週二手車輪換", "週替わり中古車"));
        });
        if (focused(r)) preview_ = {Page::Used};
        button(r, tr("Add stock list", "新增品牌车行展厅", "新增品牌車行展廳", "ディーラーを追加"), "",
               tr("Choose a dealer and type of stock", "选择汽车厂商与展厅类别", "選擇汽車廠商與展廳類別", "メーカーと種別を選択"), [this] {
            std::map<std::string, std::set<std::string>> available;
            for (const auto& d : catalog_->stock) {
                if (d.page == "complete") available[d.maker].insert("complete");
                else available[d.maker].insert({"new", "legendary"});
            }
            for (const auto& h : catalog_->halls)
                if (h.id.starts_with("dealer:") && !available.count(h.id.substr(7))) available[h.id.substr(7)] = {"new", "legendary"};
            for (const auto& m : app_.db()->mod_makers().makers()) available[m.key] = {"new", "legendary"};
            for (const auto& d : career_->dealers) available[d.maker].erase(d.page);
            Options choices;
            for (const auto& [maker, pages] : available)
                for (const auto& page : pages) choices.emplace_back(maker + "." + page, counter_name(maker, page));
            choose(tr("Add stock list", "新增品牌车行展厅", "新增品牌車行展廳", "ディーラーを追加"), std::move(choices), [this](const auto& key) {
                const auto split = key.rfind('.');
                add_dealer(key.substr(0, split), key.substr(split + 1), catalog_->dealer(key) ? "disc:" + key : "none");
            });
        });
        r.heading(tr("Dealer stock", "品牌车行列表", "品牌車行列表", "ディーラー在庫"));
        for (const auto& d : career_->dealers) {
            const auto name = counter_name(d.maker, d.page);
            button(r, name, tr_count(d.cars.size(), "car", "cars", "台车", "台車", "台"), tr("edit stock", "编辑库存", "編輯庫存", "在庫を編集"), [this, id = d.id, name] { open(Page::Dealer, name, id); });
            if (focused(r)) preview_ = {Page::Dealer, d.id};
        }
        undo(r);
        return;
    }
    if (p.page == Page::Used) {
        r.choice(tr("Default stock", "默认车源", "預設車源", "初期在庫"),
                 {tr("Empty lots", "空白车场", "空白車場", "空"), tr("Disc schedule", "原盘轮换表", "原碟輪換表", "ディスク基準")},
                 size_t(rules.used), [this](size_t i) {
            set(kProgress, "progression", "used", i ? "disc" : "none");
        });
        undo(r);
        r.heading(tr("100-week cycle", "100 周轮换周期", "100 週輪換週期", "100週サイクル"));
        for (int n = 0; n < 100; ++n) {
            const auto it = rules.weeks.find(n);
            const auto value = it == rules.weeks.end()
                ? std::string(rules.used ? tr("Disc", "原盘", "原碟", "ディスク") : tr("Empty", "空", "空", "空"))
                : std::string(it->second.file.empty() ? tr("Parent    ", "父级    ", "父級    ", "親    ") : "") +
                      tr_count(it->second.offers.size(), "car", "cars", "台车", "台車", "台");
            button(r, week_name(n), value, tr("edit week", "编辑本周", "編輯本週", "週を編集"), [this, n] {
                week_stock(n);
                open(Page::Week, week_name(n), std::to_string(n));
            });
            if (focused(r)) preview_ = {Page::Week, std::to_string(n)};
        }
        return;
    }
    if (p.page == Page::Week) return week(r, std::atoi(p.id.c_str()));
    if (p.page == Page::UsedOffer) return used_offer(r, std::atoi(p.id.c_str()), std::atoi(p.key.c_str()));
    const auto* d = career_->dealer(p.id);
    if (!d) {
        r.info(tr("Stock list removed", "展厅列表已移除", "展廳列表已移除", "リスト削除済み"), p.id);
        return undo(r);
    }
    if (p.page == Page::Dealer) {
        p.title = counter_name(d->maker, d->page);
        return dealer(r, *d);
    }
    const auto o = std::find_if(d->cars.begin(), d->cars.end(), [&](const auto& entry) { return entry.car == p.key; });
    if (o == d->cars.end()) {
        r.info(tr("Car removed", "车辆已移除", "車輛已移除", "車種削除済み"), p.key);
        return undo(r);
    }
    const auto id = d->id, file = d->file, section = "offer:" + o->car;
    const auto index = size_t(o - d->cars.begin());
    r.heading(tr("Sale details", "销售设置", "銷售設定", "販売設定"));
    const auto* model = cars_->find(o->car);
    const int price = int(o->price.value_or(model ? model->price : 0));
    button(r, tr("Price", "售价", "售價", "価格"), asking_price(*cars_, *o), tr("set price", "设置价格", "設定價格", "価格を設定"), [this, file, section, price] {
        number(tr("Price in credits", "售价（Cr.）", "售價（Cr.）", "価格 (Cr.)"), price, 0, 999999999, [this, file, section](int n) { set(file, section, "price", std::to_string(n)); });
    });
    if (o->price) button(r, tr("Use list price", "恢复原厂定价", "恢復原廠定價", "定価に戻す"), "", tr("charge the normal price", "使用车辆默认价格", "使用車輛預設價格", "通常価格を使用"), [this, file, section] { set(file, section, "price", "disc"); });
    condition(r, tr("Purchase requirements", "购买解锁条件", "購買解鎖條件", "購入条件"), file, section, o->gate);
    if (d->cars.size() > 1) {
        std::vector<std::string> positions;
        for (size_t i = 1; i <= d->cars.size(); ++i) positions.push_back(std::to_string(i));
        r.choice(tr("Position", "展厅位置", "展廳位置", "並び順"), positions, index, [this, id, index](size_t i) {
            const auto* d = career_->dealer(id);
            if (!d || i == index || i >= d->cars.size()) return;
            auto list = labels(*d);
            auto moved = list[index];
            list.erase(list.begin() + long(index));
            list.insert(list.begin() + long(i), moved);
            list_cars(*d, std::move(list));
        });
    }
    if (document(file).find(section))
        button(r, tr("Reset offer", "重置该车设置", "重設該車設定", "設定をリセット"), "", tr("restore price and unlock", "恢复原价格与解锁条件", "恢復原價格與解鎖條件", "価格と条件を元に戻す"), [this, file, section] {
            auto doc = draft_->open(file);
            remove_section(doc, section);
            write(file, doc);
        });
    button(r, tr("Remove from stock", "从展厅下架", "從展廳下架", "ラインナップから削除"), "", tr("stop selling this car here", "不再在此车行出售此车", "不再在此車行出售此車", "この車種を販売停止"), [this, id, index] {
        const auto* d = career_->dealer(id);
        if (!d) return;
        auto list = labels(*d);
        list.erase(list.begin() + long(index));
        list_cars(*d, std::move(list));
        if (refresh_) back();
    });
    undo(r);
}

const std::vector<UsedOffer>& Creator::week_stock(int n) {
    const auto& rules = career_->rules;
    const auto it = rules.weeks.find(n);
    if (it != rules.weeks.end()) return it->second.offers;
    static const std::vector<UsedOffer> empty;
    if (!rules.used || !catalog_->used_week) return empty;
    if (!stock_.count(n)) stock_.emplace(n, catalog_->used_week(n));
    return stock_.at(n);
}

Ini Creator::week_file(int n) {
    const auto& rules = career_->rules;
    auto doc = draft_->open(week_path(rules, n));
    if (!doc.get("week", "source")) {
        const auto it = rules.weeks.find(n);
        const auto source = it != rules.weeks.end() && it->second.file.empty() ? "parent" : rules.used ? "disc" : "none";
        doc.set("week", "source", source);
    }
    return doc;
}

void Creator::week(PageRows& r, int n) {
    const auto& rules = career_->rules;
    const auto path = week_path(rules, n);
    const auto& stock = week_stock(n);
    const auto local = rules.weeks.find(n);
    const auto lots = lot_names();
    const auto source = local != rules.weeks.end() && local->second.file.empty() ? "parent" :
        document(path).get("week", "source").value_or(rules.used ? "disc" : "none");
    r.info(tr("Starting stock", "初始车源", "初始車源", "初期在庫"),
           source == "parent" ? tr("Parent campaign", "父级生涯", "父級生涯", "親キャンペーン")
           : source == "disc" ? tr("Disc", "原盘轮换", "原碟輪換", "ディスク基準")
                              : tr("Empty", "空车场", "空車場", "空"));
    button(r, tr("Add used car", "添加二手车", "新增二手車", "中古車を追加"), "",
           tr("choose a lot, car and color", "选择车场、车型与车漆", "選擇車場、車型與車漆", "売場・車種・色を選択"), [this, n, path, lots] {
        choose(tr("Used car lot", "二手车场", "二手車場", "中古車売場"), {{"0", lots[0]}, {"1", lots[1]}, {"2", lots[2]}}, [this, n, path](const auto& which) {
            const int lot = std::atoi(which.c_str());
            const auto& stock = week_stock(n);
            if (std::count_if(stock.begin(), stock.end(), [&](const auto& o) { return o.lot == lot; }) >= (lot == 2 ? 96 : 80))
                return say(tr("This lot is full.", "该二手车场车位已满。", "該二手車場車位已滿。", "この売場は満車です。"), true);
            // Reuse a removed slot only when all previously unused ones are taken.
            std::set<int> taken;
            for (const auto& o : stock) taken.insert(o.slot);
            const auto& doc = document(path);
            int slot = -1;
            for (int i = 0; i < 256; ++i) {
                const int candidate = (lot * 80 + i) % 256;
                if (taken.count(candidate)) continue;
                if (slot < 0) slot = candidate;
                if (!doc.find("offer:" + std::to_string(candidate))) { slot = candidate; break; }
            }
            if (slot < 0) return say(tr("This week has no free slots.", "本周已无可用二手车槽位。", "本週已無可用二手車槽位。", "今週の空き枠がありません。"), true);
            car(tr("Used car", "选择二手车", "選擇二手車", "中古車"), {}, [this, n, slot, path, lot](const auto& c) {
                const auto section = "offer:" + std::to_string(slot);
                const auto* model = cars_->find(c.label);
                auto doc = week_file(n);
                remove_section(doc, section);
                doc.set(section, "lot", std::to_string(lot));
                doc.set(section, "car", c.label);
                doc.set(section, "paint", std::to_string(c.paint));
                doc.set(section, "price", std::to_string(model ? model->price : 0));
                if (write(path, doc)) open(Page::UsedOffer, tr("Used car", "二手车详情", "二手車詳情", "中古車"), std::to_string(n), std::to_string(slot));
            }, true);
        });
    });
    button(r, tr("Replace week", "重置本周车源", "重設本週車源", "今週の在庫を置換"), "",
           tr("start from an empty week or the disc", "清空或恢复原盘本周二手车", "清空或恢復原碟本週二手車", "空またはディスク基準に戻す"), [this, path] {
        choose(tr("Replace this week's stock", "替换本周二手车", "替換本週二手車", "今週の在庫を置換"),
               {{"none", tr("Empty all three lots", "清空全部三个车场", "清空全部三個車場", "3売場すべて空にする")},
                {"disc", tr("Use disc stock", "恢复原盘车源", "恢復原碟車源", "ディスク在庫を使用")},
                {"reset", tr("Reset to schedule", "重置回默认周期表", "重設回預設週期表", "スケジュールにリセット")}},
               [this, path](const auto& action) {
            if (action == "reset") apply({{path, std::nullopt}});
            else {
                Ini doc;
                doc.set("week", "source", action);
                write(path, doc);
            }
        });
    });
    undo(r);
    for (size_t lot = 0; lot < lots.size(); ++lot) {
        r.heading(lots[lot]);
        for (const auto& o : stock) {
            if (o.lot != int(lot)) continue;
            button(r, cars_->name(o.car), o.price ? credits(*o.price) : tr("Disc price", "原盘价格", "原碟價格", "ディスク価格"),
                   tr("edit used car", "编辑二手车", "編輯二手車", "中古車を編集"), [this, n, slot = o.slot] {
                open(Page::UsedOffer, tr("Used car", "二手车详情", "二手車詳情", "中古車"), std::to_string(n), std::to_string(slot));
            });
            if (focused(r)) preview_ = {Page::UsedOffer, std::to_string(n), std::to_string(o.slot)};
        }
    }
}

void Creator::used_offer(PageRows& r, int n, int slot) {
    const auto& rules = career_->rules;
    const auto path = week_path(rules, n);
    const auto& stock = week_stock(n);
    const auto lots = lot_names();
    const auto o = std::find_if(stock.begin(), stock.end(), [&](const auto& row) { return row.slot == slot; });
    if (o == stock.end()) {
        r.info(tr("Offer removed", "该二手车已移除", "該二手車已移除", "削除済み"), std::to_string(slot));
        return undo(r);
    }
    pages_.back().title = cars_->name(o->car);
    const auto section = "offer:" + std::to_string(slot);
    const auto week = rules.weeks.find(n);
    const bool inherited = week == rules.weeks.end() || week->second.source_slots.count(slot);
    const auto change = [this, n, path, section](const std::string& key, const std::string& value) {
        auto doc = week_file(n);
        doc.set(section, key, value);
        write(path, doc);
    };
    r.info(tr("Permanent slot", "固定车位槽", "固定車位槽", "スロット番号"), std::to_string(slot));
    button(r, tr("Car", "车型", "車型", "車種"), cars_->name(o->car), tr("change car or color", "更换车型或车漆", "更換車型或車漆", "車種・色を変更"), [this, n, section, path, label = o->car] {
        car(tr("Used car", "选择二手车", "選擇二手車", "中古車"), label, [this, n, path, section](const auto& c) {
            auto doc = week_file(n);
            doc.set(section, "car", c.label);
            doc.set(section, "paint", std::to_string(c.paint));
            write(path, doc);
        }, true);
    });
    const int paint = o->paint < 0 ? -1 : cars_->place(o->car, o->paint);
    r.info(tr("Color", "车漆颜色", "車漆顏色", "ボディカラー"),
           o->paint < 0 ? tr("Random", "随机车漆", "隨機車漆", "ランダム")
           : paint < 0  ? std::string(tr("Color ", "车漆 #", "車漆 #", "カラー ")) + std::to_string(o->paint + 1)
                        : cars_->paints(o->car)[size_t(paint)].name);
    r.choice(tr("Lot", "所属车场", "所屬車場", "売場"), lots, size_t(o->lot), [change](size_t i) { change("lot", std::to_string(i)); });
    button(r, tr("Price", "售价", "售價", "価格"), o->price ? credits(*o->price) : tr("Disc price", "原盘价格", "原碟價格", "ディスク価格"),
           tr("set price", "设置价格", "設定價格", "価格を設定"), [this, change, price = o->price] {
        number(tr("Price in credits", "售价（Cr.）", "售價（Cr.）", "価格 (Cr.)"), price.value_or(-1), 0, 999999999, [change](int x) { change("price", std::to_string(x)); });
    });
    if (o->price && inherited)
        button(r, tr("Use disc price", "恢复原盘价格", "恢復原碟價格", "ディスク価格を使用"), "",
               tr("recalculate price", "重新按原盘公式定价", "重新按原碟公式定價", "価格を再計算"), [change] { change("price", "disc"); });
    button(r, tr("Mileage", "行驶里程", "行駛里程", "走行距離"),
           o->km ? std::to_string(*o->km) + " km" : tr("Disc mileage", "原盘里程", "原碟里程", "ディスク距離"),
           tr("set odometer", "设置里程表读数", "設定里程表讀數", "走行距離を設定"), [this, change, km = o->km] {
        number(tr("Kilometers", "里程数（km）", "里程數（km）", "走行距離 (km)"), km.value_or(-1), 0, 100000, [change](int x) { change("mileage", std::to_string(x)); });
    });
    if (o->km)
        button(r, tr("Use disc mileage", "恢复原盘里程", "恢復原碟里程", "ディスク距離を使用"), "",
               tr("recalculate mileage", "恢复原盘默认里程", "恢復原碟預設里程", "走行距離を再計算"), [change] { change("mileage", "disc"); });
    condition(r, tr("Purchase requirements", "购买解锁条件", "購買解鎖條件", "購入条件"), path, section, o->gate, cars_->name(o->car));
    if (inherited && document(path).find(section))
        button(r, tr("Reset offer", "重置该二手车", "重設該二手車", "設定をリセット"), "",
               tr("restore the original car and price", "恢复原车型与价格", "恢復原車型與價格", "元の車種と価格に戻す"), [this, n, path, section] {
            auto doc = week_file(n);
            remove_section(doc, section);
            write(path, doc);
        });
    button(r, tr("Remove offer", "移除该二手车", "移除該二手車", "削除する"), "",
           tr("remove from this week", "从本周车场下架", "從本週車場下架", "今週の在庫から削除"), [this, n, path, section, inherited] {
        auto doc = week_file(n);
        remove_section(doc, section);
        if (inherited) doc.set(section, "remove", "yes");
        if (write(path, doc)) back();
    });
    undo(r);
}

} // namespace gt4r::campaign
