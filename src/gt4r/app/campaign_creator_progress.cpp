#include "gt4r/app/campaign_creator.h"
#include "gt4r/campaign/progress.h"
#include "gt4r/save/codec.h"

#include <algorithm>
#include <charconv>

namespace gt4r::campaign {
namespace {

std::string license_title(const std::string& id) {
    if (id == "coffee") return tr("Coffee breaks", "休闲挑战（咖啡时间）", "休閒挑戰（咖啡時間）", "コーヒーブレイク");
    std::string label = id;
    for (auto& c : label) c = char(std::toupper((unsigned char)c));
    return std::string(tr("License ", "驾照 ", "駕照 ", "ライセンス ")) + label;
}

std::string mission_number(const std::string& id) {
    return id.starts_with("l0m") ? std::to_string(std::atoi(id.c_str() + 3)) : id;
}

std::string mission_title(const Catalog& catalog, const std::string& id) {
    const auto it = catalog.missions.find(id);
    auto title = std::string(tr("Mission ", "任务 ", "任務 ", "ミッション ")) + mission_number(id);
    if (it != catalog.missions.end() && can_show(it->second) && !it->second.empty()) title += "    " + it->second;
    return title;
}

std::string required_list(const std::set<std::string>& ids) {
    return ids.empty() ? "none" : join({ids.begin(), ids.end()});
}

} // namespace

std::string Creator::describe(const Requirement& goal) const {
    switch (goal.kind) {
    case Goal::Win: {
        const auto* e = career_->event(goal.id);
        if (!e) return std::string(tr("Win ", "赢得赛事 ", "贏得賽事 ", "優勝: ")) + goal.id;
        const auto title = e->title(*catalog_);
        const bool shared = std::any_of(career_->events.begin(), career_->events.end(), [&](const auto& other) {
            return &other != e && other.title(*catalog_) == title;
        });
        return std::string(tr("Win ", "赢得 ", "贏得 ", "優勝: ")) + title + (shared ? " (" + goal.id + ")" : "");
    }
    case Goal::Hall:
        return ui_lang() == UiLang::En
            ? "Win " + std::to_string(goal.count) + " in " + hall_name(goal.id)
            : std::string(tr("", "在 ", "在 ", "")) + hall_name(goal.id) + tr("", " 赢得 ", " 贏得 ", " で ") + std::to_string(goal.count) + tr("", " 场", " 場", " 勝");
    case Goal::License:
        return goal.id == "coffee" ? std::string(tr("Complete the coffee breaks", "完成全部休闲挑战", "完成全部休閒挑戰", "コーヒーブレイク全制覇"))
                                   : std::string(tr("Earn ", "考取 ", "考取 ", "取得: ")) + license_title(goal.id);
    case Goal::Mission: return mission_title(*catalog_, goal.id);
    case Goal::Completion:
        return std::string(tr("Reach ", "完成度达到 ", "完成度達到 ", "達成率 ")) + percentage(goal.count) + tr("% completion", "%", "%", "% 以上");
    }
    return {};
}

std::string Creator::describe(const Gate& gate, const std::string& empty) const {
    if (gate.empty()) return empty;
    if (gate.conditions.size() == 1) return describe(gate.conditions.front());
    if (gate.conditions.size() == 2)
        return gate.any ? tr("Either condition", "满足任一条件", "滿足任一條件", "いずれかを満たす")
                        : tr("Both conditions", "同时满足两项条件", "同時滿足兩項條件", "両方満たす");
    return (gate.any ? std::string(tr("Any of ", "满足以下 ", "滿足以下 ", "以下 ")) : std::string(tr("All ", "满足全部 ", "滿足全部 ", "すべて "))) +
           std::to_string(gate.conditions.size()) +
           (gate.any ? tr(" conditions", " 项中的任意一项", " 項中的任意一項", " 件のいずれか") : tr(" conditions", " 项条件", " 項條件", " 件"));
}

void Creator::condition(PageRows& r, const std::string& title, const std::string& path, const std::string& section, const Gate& gate,
                        const std::string& subject) {
    const auto value = describe(gate, section == "ending" ? tr("100% completion", "100% 完成度", "100% 完成度", "達成率100%")
                                      : section.starts_with("reward:") ? tr("Choose a goal", "请选择达成目标", "請選擇達成目標", "達成目標を選択")
                                                                       : tr("None", "无限制", "無限制", "なし"));
    button(r, title, value, tr("Edit requirements", "编辑解锁条件", "編輯解鎖條件", "条件を編集"), [=, this] {
        gate_ = gate, gate_path_ = path, gate_section_ = section;
        open(Page::Gate, std::string(gt3r::trim(title)), subject);
    });
}

void Creator::save_gate(bool reset) {
    auto doc = gate_path_.starts_with("used/") ? week_file(std::atoi(gate_path_.c_str() + 5)) : draft_->open(gate_path_);
    set_gate(doc, gate_section_, reset ? nullptr : &gate_);
    if (write(gate_path_, doc) && reset) back();
}

void Creator::build_gate(PageRows& r) {
    r.choice(tr("Match", "条件匹配方式", "條件匹配方式", "判定方式"),
             {tr("All conditions", "满足全部条件", "滿足全部條件", "すべて満たす"), tr("Any condition", "满足任一条件", "滿足任一條件", "いずれか1つ")},
             size_t(gate_.any), [this](size_t i) {
        gate_.any = i == 1;
        if (!gate_.empty()) save_gate();
    });
    const auto add = [this](Requirement req) {
        if (std::any_of(gate_.conditions.begin(), gate_.conditions.end(), [&](const auto& g) {
                return g.kind == req.kind && g.id == req.id && g.count == req.count;
            })) return say(tr("That condition is already on the list.", "该条件已在列表中。", "該條件已在列表中。", "その条件は既に追加されています。"));
        gate_.conditions.push_back(std::move(req));
        save_gate();
    };
    r.heading(tr("Add condition", "添加解锁条件", "新增解鎖條件", "条件を追加"));
    button(r, tr("Win an event", "赢得指定赛事", "贏得指定賽事", "イベント優勝"), "", tr("Choose an event", "选择赛事", "選擇賽事", "イベントを選択"), [this, add] {
        choose(tr("Win an event", "赢得指定赛事", "贏得指定賽事", "イベント優勝"), events(), [add](auto id) { add({Goal::Win, id}); });
    });
    button(r, tr("Wins in a hall", "在指定大厅获胜次数", "在指定大廳獲勝次數", "ホール内勝利数"), "", tr("choose a hall and count", "选择大厅与胜场数", "選擇大廳與勝場數", "ホールと勝利数を選択"), [this, add] {
        choose(tr("Choose a hall", "选择赛事大厅", "選擇賽事大廳", "ホールを選択"), halls(false), [this, add](const auto& id) {
            int count = 0;
            for (const auto& e : career_->events) if (e.hall == id) ++count;
            number(std::string(tr("Wins in ", "获胜场数：", "獲勝場數：", "勝利数: ")) + hall_name(id), 1, 1, count, [add, id](int n) { add({Goal::Hall, id, n}); });
        });
    });
    button(r, tr("Earn a license", "考取指定驾照", "考取指定駕照", "ライセンス取得"), "", tr("choose a category", "选择驾照等级", "選擇駕照等級", "カテゴリを選択"), [this, add] {
        Options list;
        for (const auto& [id, g] : career_->rules.licenses) list.emplace_back(id, license_title(id));
        choose(tr("Earn a license", "考取指定驾照", "考取指定駕照", "ライセンス取得"), std::move(list), [add](auto id) { add({Goal::License, id}); });
    });
    button(r, tr("Win a mission", "完成驾驶任务", "完成駕駛任務", "ミッション達成"), "", tr("choose a mission", "选择任务关卡", "選擇任務關卡", "ミッションを選択"), [this, add] {
        Options list;
        for (const auto& [id, g] : career_->rules.missions) list.emplace_back(id, mission_title(*catalog_, id));
        choose(tr("Win a mission", "完成驾驶任务", "完成駕駛任務", "ミッション達成"), std::move(list), [add](auto id) { add({Goal::Mission, id}); });
    });
    button(r, tr("Completion", "游戏完成度", "遊戲完成度", "達成率"), "0 ~ 100%", tr("set a percentage", "设置完成度百分比", "設定完成度百分比", "達成率(%)を設定"), [this, add] {
        type(tr("Completion percentage", "完成度百分比", "完成度百分比", "達成率 (%)"), "50", [this, add](const std::string& s) {
            const auto dot = s.find('.');
            const auto* end = s.data() + std::min(dot, s.size());
            int v = 0;
            const auto result = std::from_chars(s.data(), end, v);
            if (result.ec != std::errc{} || result.ptr != end || v < 0 || v > 100 ||
                (dot != s.npos && (dot + 2 != s.size() || s.back() < '0' || s.back() > '9' || (v == 100 && s.back() != '0'))))
                return say(tr("Use 0 to 100 and at most one decimal place.", "请输入 0 到 100 之间的数字（最多 1 位小数）。", "請輸入 0 到 100 之間的數字（最多 1 位小數）。", "0〜100（小数第1位まで）で入力してください。"), true);
            add({Goal::Completion, {}, 10 * v + (dot == s.npos ? 0 : s.back() - '0')});
        });
    });
    r.heading(tr("Current conditions", "当前已设条件", "目前條件", "現在の条件"));
    if (gate_.empty())
        r.info(tr("None", "无", "無", "なし"),
               gate_section_ == "ending" ? tr("Finish at 100% completion", "达到 100% 完成度触发结局", "達到 100% 完成度觸發結局", "達成率100%でクリア")
               : gate_section_.starts_with("reward:") ? tr("Add at least one condition", "请至少添加一项条件", "請至少新增一項條件", "条件を1つ以上追加")
                                                      : tr("No extra requirements", "无额外限制", "無額外限制", "追加条件なし"));
    for (size_t i = 0; i < gate_.conditions.size(); ++i)
        button(r, describe(gate_.conditions[i]), tr("Remove", "移除", "移除", "削除"), tr("remove condition", "删除此条件", "刪除此條件", "条件を削除"), [this, i] {
            gate_.conditions.erase(gate_.conditions.begin() + long(i));
            save_gate();
        });
    if (!gate_.empty())
        button(r, tr("Clear all conditions", "清空全部条件", "清空全部條件", "すべてクリア"), "", tr("remove requirements", "移除所有限制", "移除所有限制", "全条件を削除"), [this] { gate_ = {}; save_gate(); });
    button(r, tr("Restore original requirements", "恢复原盘默认条件", "恢復原碟預設條件", "元の条件に戻す"), "", tr("Undo custom requirements", "撤销自定义条件", "撤銷自訂條件", "カスタム条件を取消"), [this] { save_gate(true); });
}

void Creator::targets(PageRows& r, bool licenses) {
    const auto& rules = career_->rules;
    const auto& active = licenses ? rules.licenses : rules.missions;
    const auto& required = licenses ? rules.required_licenses : rules.required_missions;
    const std::string key = licenses ? "licenses" : "missions";
    const auto change = [this, key, licenses](const std::string& id, size_t value) {
        const auto& rules = career_->rules;
        auto doc = draft_->open(kProgress);
        if (id.empty()) {
            doc.set("progression", key, value ? "disc" : "none");
            doc.set("progression", "required_" + key, value == 2 ? "all" : "none");
        } else {
            std::set<std::string> included;
            for (const auto& [name, g] : licenses ? rules.licenses : rules.missions) included.insert(name);
            auto goals = licenses ? rules.required_licenses : rules.required_missions;
            if (value) included.insert(id);
            else included.erase(id);
            if (value == 2) goals.insert(id);
            else goals.erase(id);
            doc.set("progression", key, required_list(included));
            doc.set("progression", "required_" + key, required_list(goals));
        }
        write(kProgress, doc);
    };
    button(r, tr("Set all", "批量设置全部", "批次設定全部", "一括設定"),
           tr_count(active.size(), "included", "included", "项已开放", "項已開放", "件有効"),
           tr("change the entire list", "统一修改所有条目状态", "統一修改所有條目狀態", "一覧全体を変更"), [this, key, licenses, change] {
        choose(licenses ? tr("All licenses", "批量设置驾照", "批次設定駕照", "全ライセンス")
                        : tr("All missions", "批量设置驾驶任务", "批次設定駕駛任務", "全ミッション"),
               {{"0", tr("Off", "关闭", "關閉", "オフ")},
                {"1", tr("Optional", "开放（选修）", "開放（選修）", "任意")},
                {"2", tr("Required for completion", "开放（计入 100% 必修）", "開放（計入 100% 必修）", "必須")},
                {"reset", tr("Reset to source", "恢复原盘默认", "恢復原碟預設", "元に戻す")}},
               [this, key, change](const auto& value) {
            if (value != "reset") return change({}, size_t(value.front() - '0'));
            auto doc = draft_->open(kProgress);
            doc.remove("progression", key);
            doc.remove("progression", "required_" + key);
            write(kProgress, doc);
        });
    });
    undo(r);
    const auto one = [&](const std::string& id, const std::string& name, const std::string& section) {
        const auto it = active.find(id);
        r.choice(name, {tr("Off", "关闭", "關閉", "オフ"), tr("Optional", "选修", "選修", "任意"), tr("Required", "必修", "必修", "必須")},
                 it == active.end() ? 0 : required.count(id) ? 2 : 1,
                 [change, id](size_t i) { change(id, i); });
        if (it != active.end()) condition(r, tr("    Requirements", "    解锁条件", "    解鎖條件", "    解放条件"), kProgress, section, it->second, name);
    };
    if (licenses) {
        for (const std::string id : {"b", "a", "ib", "ia", "s", "coffee"})
            if (catalog_->licenses.count(id)) one(id, license_title(id), "license:" + id);
    } else {
        for (const auto& [id, name] : catalog_->missions) one(id, mission_title(*catalog_, id), "mission:" + mission_number(id));
    }
}

void Creator::add_reward(const std::string& event) {
    car(event.empty() ? tr("Milestone reward", "里程碑奖品车", "里程碑獎品車", "達成報酬") : tr("Bonus car", "附加奖品车", "附加獎品車", "ボーナスカー"), {}, [this, event](const auto& c) {
        auto doc = draft_->open(kProgress);
        auto id = std::string("reward_1");
        for (int n = 2; career_->rules.settings.find("reward:" + id); ++n) id = "reward_" + std::to_string(n);
        const auto section = "reward:" + id;
        doc.set(section, "car", c.label);
        doc.set(section, "paint", std::to_string(c.paint));
        if (!event.empty()) doc.set(section, "requires_win", event);
        if (write(kProgress, doc)) {
            open(Page::Reward, tr("Custom reward", "自定义奖励", "自訂獎勵", "カスタム報酬"), id);
            pages_.back().focus_id = id;
        }
    }, true);
}

void Creator::reward_row(PageRows& r, const Reward& reward, const std::string& label) {
    button(r, label, cars_->name(reward.car), tr("Edit the prize car and requirements", "编辑奖品车与获取条件", "編輯獎品車與取得條件", "報酬車と条件を編集"), [this, id = reward.id] {
        open(Page::Reward, tr("Custom reward", "自定义奖励", "自訂獎勵", "カスタム報酬"), id);
    }).bad = reward.gate.empty();
    if (focused(r)) preview_ = {Page::Reward, reward.id};
}

std::string Creator::milestone_count() const {
    const auto total = career_->milestone_counts().active;
    return tr_count(total, "car", "cars", "台奖车", "台獎車", "台");
}

void Creator::milestone_link(PageRows& r) {
    button(r, tr("Milestone rewards", "里程碑奖车", "里程碑獎車", "達成報酬"), milestone_count(),
           tr("Edit rewards for licenses, missions and campaign progress", "编辑驾照、任务与完成度里程碑奖品车", "編輯駕照、任務與完成度里程碑獎品車", "ライセンス・ミッション・達成率報酬を編集"), [this] {
        open(Page::Milestones, tr("Milestone rewards", "里程碑奖车", "里程碑獎車", "達成報酬"));
    });
    if (focused(r)) preview_ = {Page::Milestones};
}

void Creator::milestones(PageRows& r) {
    const auto& rules = career_->rules;
    r.heading(tr("Custom rewards", "自定义奖车", "自訂獎車", "カスタム報酬"));
    button(r, tr("Add milestone reward", "新增里程碑奖车", "新增里程碑獎車", "達成報酬を追加"), "",
           tr("Choose a car, color and requirements", "选择奖品车、车漆与解锁条件", "選擇獎品車、車漆與解鎖條件", "車種・色・条件を選択"), [this] { add_reward(); });
    for (const auto& reward : rules.rewards) {
        if (career_->bonus_event(reward)) continue;
        reward_row(r, reward, describe(reward.gate, tr("Needs a condition", "尚未设置条件", "尚未設定條件", "条件を設定")));
    }
    std::string section;
    for (const auto& source : catalog_->awards) {
        if (!source.milestone()) continue;
        const auto a = rules.apply_changes(source);
        std::string group, name;
        if (a.kind == "license" || a.kind == "all_silver" || a.kind == "all_gold") {
            group = tr("Licenses", "驾照奖励", "駕照獎勵", "ライセンス");
            const auto title = license_title(license_id(a.detail));
            name = a.kind == "license" ? std::string(tr("Pass ", "通过 ", "通過 ", "合格: ")) + title
                                       : title + (a.kind == "all_silver" ? tr(", silver or better", "（全银以上）", "（全銀以上）", "（オールシルバー以上）")
                                                                         : tr(", all gold", "（全金）", "（全金）", "（オールゴールド）"));
        } else if (a.kind.starts_with("mission_")) {
            group = tr("Driving missions", "驾驶任务奖励", "駕駛任務獎勵", "ドライビングミッション");
            const std::string place = a.kind == "mission_2nd" ? tr("Top two in ", "前二完成 ", "前二完成 ", "2位以内: ")
                                      : a.kind == "mission_3rd" ? tr("Top three in ", "前三完成 ", "前三完成 ", "3位以内: ")
                                                                : tr("Win ", "通关 ", "通關 ", "クリア: ");
            name = place + tr("missions ", "任务 ", "任務 ", "ミッション ") + join(values(a.detail), " ~ ");
        } else if (a.kind == "achievement") {
            group = tr("Campaign completion", "完成度里程碑", "完成度里程碑", "達成率");
            name = a.detail + tr("% complete", "% 完成度", "% 完成度", "% 達成");
        } else if (a.kind == "hall_clear") {
            group = tr("Win every event", "大厅全制霸", "大廳全制霸", "ホール全制覇");
            name = display_name(a.detail);
            for (const auto& h : catalog_->halls) if (h.list == a.detail) name = hall_name(h.id);
        } else if (a.kind.starts_with("aspec_")) {
            group = tr("A-spec points", "A-Spec 点数奖励", "A-Spec 點數獎勵", "A-Specポイント");
            name = std::string(tr("Reward ", "奖励 ", "獎勵 ", "報酬 ")) + a.detail;
        } else {
            group = tr("Other milestones", "其他里程碑", "其他里程碑", "その他");
            name = display_name(a.kind) + "    " + a.detail;
        }
        if (group != section) r.heading(section = group);
        const auto value = a.removed() ? std::string(tr("Removed", "已移除", "已移除", "削除済み"))
                           : rules.includes(a) ? cars_->name(a.content) : std::string(tr("Off", "未启用", "未啟用", "オフ"));
        button(r, name, value, tr("Change or remove this reward", "更换奖品车或移除此奖励", "更換獎品車或移除此獎勵", "報酬を変更または削除"), [this, id = a.id, label = a.removed() ? source.content : a.content, name] {
            choose(name,
                   {{"car", tr("Change car", "更换奖品车", "更換獎品車", "車種を変更")},
                    {"none", tr("Remove reward", "移除此奖励", "移除此獎勵", "報酬を削除")},
                    {"reset", tr("Reset to source", "恢复原盘默认", "恢復原碟預設", "元に戻す")}}, [this, id, label](const auto& action) {
                if (action == "car") return car(tr("Prize car", "选择奖品车", "選擇獎品車", "プレゼントカー"), label, [this, id](const auto& c) { set(kProgress, "awards", id, c.label); });
                set(kProgress, "awards", id, action == "none" ? std::optional<std::string>("none") : std::nullopt);
            });
        });
        if (focused(r)) preview_ = {Page::Milestones, a.id, name};
    }
    undo(r);
}

void Creator::progression_pages(Panel& p) {
    auto& r = p.rows;
    const auto& rules = career_->rules;
    if (p.page == Page::Licenses || p.page == Page::Missions) return targets(r, p.page == Page::Licenses);
    if (p.page == Page::Milestones) return milestones(r);
    if (p.page == Page::Reward) {
        const auto it = std::find_if(rules.rewards.begin(), rules.rewards.end(), [&](const auto& a) { return a.id == p.id; });
        if (it == rules.rewards.end()) {
            r.info(tr("Reward removed", "奖励已移除", "獎勵已移除", "報酬削除済み"), p.id);
            return undo(r);
        }
        const auto section = "reward:" + it->id;
        const auto* target = career_->bonus_event(*it);
        p.title = target ? tr("Bonus car", "附加奖品车", "附加獎品車", "ボーナスカー") : tr("Custom reward", "自定义奖励", "自訂獎勵", "カスタム報酬");
        button(r, tr("Prize car", "奖品车型", "獎品車型", "プレゼントカー"), cars_->name(it->car),
               tr("Choose a car and factory color", "选择车辆与原厂车漆", "選擇車輛與原廠車漆", "車種と色を選択"), [this, section, label = it->car] {
            car(tr("Prize car", "选择奖品车", "選擇獎品車", "プレゼントカー"), label, [this, section](const auto& c) {
                auto doc = draft_->open(kProgress);
                doc.set(section, "car", c.label);
                doc.set(section, "paint", std::to_string(c.paint));
                write(kProgress, doc);
            }, true);
        });
        Options paints{{"-1", tr("Random", "随机车漆", "隨機車漆", "ランダム")}};
        for (const auto& paint : cars_->paints(it->car))
            if (!paint.custom) paints.emplace_back(std::to_string(paint.pick), paint.name);
        const auto selected = std::to_string(it->paint);
        if (std::none_of(paints.begin(), paints.end(), [&](const auto& p) { return p.first == selected; }))
            paints.emplace_back(selected, std::string(tr("Color ", "车漆 #", "車漆 #", "カラー ")) + std::to_string(it->paint + 1));
        r.pick(tr("Color", "车漆颜色", "車漆顏色", "ボディカラー"), paints, selected, [this, section](const auto& paint) { set(kProgress, section, "paint", paint); });
        condition(r, tr("Requirements", "获取条件", "取得條件", "獲得条件"), kProgress, section, it->gate, cars_->name(it->car));
        if (p.focus_id == it->id) p.focus_last();
        r.choice(tr("Frequency", "获取频率", "取得頻率", "獲得頻度"),
                 {tr("Once", "仅限一次", "僅限一次", "1回のみ"), tr("Repeat", "可重复获取", "可重複取得", "繰り返し")},
                 size_t(it->repeat), [this, section](size_t i) { set(kProgress, section, "repeat", i ? "yes" : "no"); });
        const auto& parent = pages_[pages_.size() - 2];
        if (target && (parent.page != Page::Event || parent.id != target->id))
            r.info(tr("Listed under Events", "归属赛事", "歸屬賽事", "所属イベント"), target->title(*catalog_));
        if (!target && parent.page == Page::Event)
            r.info(tr("Listed under Progression", "归属进度", "歸屬進度", "所属区分"), tr("Milestone rewards", "里程碑奖车", "里程碑獎車", "達成報酬"));
        r.info(tr("Reward ID", "奖励 ID", "獎勵 ID", "報酬ID"), it->id);
        button(r, target ? tr("Remove bonus car", "移除附加奖车", "移除附加獎車", "ボーナス車を削除")
                         : tr("Remove reward", "移除此奖励", "移除此獎勵", "報酬を削除"), "",
               tr("Remove this reward", "删除该奖励项", "刪除該獎勵項", "この報酬を削除"), [this, section] {
            auto doc = draft_->open(kProgress);
            remove_section(doc, section);
            if (doc.get("progression", "source")) doc.set(section, "remove", "yes");
            if (write(kProgress, doc)) back();
        });
        return undo(r);
    }

    r.heading(tr("New game", "新档开局设置", "新檔開局設定", "ニューゲーム設定"));
    r.choice(tr("Progression rules", "进度解锁模式", "進度解鎖模式", "進行ルール"),
             {tr("Open", "自由开放（全大厅免锁）", "自由開放（全大廳免鎖）", "オープン"), tr("Disc rules", "沿用原盘解锁规则", "沿用原碟解鎖規則", "ディスク基準")},
             size_t(rules.disc), [this](size_t i) { set(kProgress, "progression", "preset", i ? "disc" : "open"); });
    button(r, tr("Starting credits", "初始资金", "初始資金", "初期所持金"),
           rules.credits ? credits(*rules.credits) : tr("Disc amount", "原盘默认金额", "原碟預設金額", "ディスク基準"),
           tr("set one-time opening balance", "设置新存档初始金钱", "設定新存檔初始金錢", "初期所持金を設定"), [this] {
        number(tr("Starting credits", "初始资金（Cr.）", "初始資金（Cr.）", "初期所持金 (Cr.)"), int(career_->rules.credits.value_or(-1)), 0, 999999999,
               [this](int n) { set(kProgress, "progression", "starting_credits", std::to_string(n)); });
    });
    if (rules.credits)
        button(r, tr("Use disc credits", "恢复原盘初始资金", "恢復原碟初始資金", "ディスク初期額に戻す"), "",
               tr("restore opening balance", "还原默认开局金钱", "還原預設開局金錢", "初期額を元に戻す"), [this] { set(kProgress, "progression", "starting_credits", "disc"); });
    r.choice(tr("Starting garage", "初始车库", "初始車庫", "初期ガレージ"),
             {tr("Empty", "空车库", "空車庫", "空"), tr("Disc cars", "沿用原盘初始车", "沿用原碟初始車", "ディスク基準")},
             size_t(rules.disc_garage), [this](size_t i) {
        set(kProgress, "progression", "garage", i ? "disc" : "empty");
    });
    if (!save::online_test_product(catalog_->disc.product))
        r.choice(tr("Earlier save transfer", "前作存档继承", "前作存檔繼承", "過去作引き継ぎ"),
                 {tr("Off", "关闭", "關閉", "オフ"), tr("Disc rules", "允许（原盘规则）", "允許（原碟規則）", "ディスク基準")},
                 size_t(rules.transfer), [this](size_t i) {
            set(kProgress, "progression", "transfer", i ? "disc" : "none");
        });
    r.heading(tr("Activities and rewards", "驾照、任务与里程碑", "駕照、任務與里程碑", "アクティビティと報酬"));
    button(r, tr("Licenses", "驾照考试", "駕照考試", "ライセンス"),
           tr_count(rules.licenses.size(), "category", "categories", "个等级", "個等級", "カテゴリ"),
           tr("Choose available and required licenses", "设置开放与必修驾照", "設定開放與必修駕照", "ライセンスの開放・必須を設定"), [this] { open(Page::Licenses, tr("Licenses", "驾照考试", "駕照考試", "ライセンス")); });
    button(r, tr("Driving missions", "驾驶任务", "駕駛任務", "ドライビングミッション"),
           tr_count(rules.missions.size(), "offered", "offered", "项开放", "項開放", "件公開"),
           tr("Choose available and required missions", "设置开放与必修驾驶任务", "設定開放與必修駕駛任務", "ミッションの開放・必須を設定"), [this] { open(Page::Missions, tr("Driving missions", "驾驶任务", "駕駛任務", "ドライビングミッション")); });
    milestone_link(r);
    r.heading(tr("Completion and ending", "通关完成度与结局", "通關完成度與結局", "達成率とエンディング"));
    r.info(tr("Required goals", "100% 必修目标总数", "100% 必修目標總數", "必須目標数"), std::to_string(progress(*career_, [](const auto&) { return 0; }).goals));
    if (rules.disc) {
        const auto* world = career_->event(rules.world);
        button(r, tr("World Championship", "世界锦标赛指定赛事", "世界錦標賽指定賽事", "ワールドチャンピオンシップ"),
               world ? world->title(*catalog_) : tr("No event", "未指定", "未指定", "なし"),
               tr("Choose the championship used by the disc rules", "指定触发原盘规则的世界锦标赛", "指定觸發原碟規則的世界錦標賽", "対象イベントを選択"), [this] {
            auto list = events();
            list.insert(list.begin(), {"", tr("Use the disc default", "使用原盘默认", "使用原碟預設", "ディスク初期値")});
            choose(tr("World Championship", "世界锦标赛", "世界錦標賽", "ワールドチャンピオンシップ"), std::move(list), [this](const auto& id) {
                set(kProgress, "progression", "world", id.empty() ? std::nullopt : std::optional(id));
            });
        });
    }
    r.choice(tr("Show ending", "播放通关结局动画", "播放通關結局動畫", "エンディング再生"),
             {tr("Off", "关闭", "關閉", "オフ"), tr("On", "开启", "開啟", "オン")},
             size_t(rules.ending), [this](size_t i) { set(kProgress, "progression", "ending", i ? "yes" : "no"); });
    if (rules.ending) condition(r, tr("Finish campaign", "结局触发条件", "結局觸發條件", "クリア条件"), kProgress, "ending", rules.finish);
    undo(r);
}

} // namespace gt4r::campaign
