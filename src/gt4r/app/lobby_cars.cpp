// The online lobby's cars (lobby_cars.h).

#include "gt4r/app/lobby_cars.h"

#include "gt4r/app/app.h"
#include "gt4r/app/ui_lang.h"
#include "gt4r/formats/db/mod_cars.h"
#include "gt4r/net/cpu_skill.h"

#include "base/log.h"

#include <SDL3/SDL_timer.h>

#include <algorithm>

namespace gt4r {

void LobbyCars::read(App& app, std::shared_ptr<CarCatalog> catalog, std::vector<menu::GarageChoice> garage, std::vector<std::string> favorites,
                     const net::CarBuilder* builder) {
    list_.clear(), known_.clear();
    warmed_ = 0;
    garage_ = std::move(garage), favorites_ = std::move(favorites), builder_ = builder;
    catalog_ = catalog;
    if (!catalog) return;
    db::SpecDb* db = app.db();
    auto entry = [&](const CarCatalog::Car& c) {
        gt3r::PickerCar e;
        e.label = e.model = c.label, e.name = c.name, e.maker = c.maker;
        e.mod = db && db->mod_cars().def(c.label) != nullptr;
        return e;
    };
    for (size_t k = 0; k < garage_.size(); ++k)
        if (const CarCatalog::Car* c = catalog->find(garage_[k].choice.label)) {
            gt3r::PickerCar e = entry(*c);
            e.name = std::string(tr("Garage: ", "车库：", "車庫：", "ガレージ：")) + e.name, e.garage = int(k), e.paint = garage_[k].choice.paint;
            e.wheel = garage_[k].wheel;
            list_.push_back(std::move(e));
        }
    const size_t disc = list_.size();
    for (const CarCatalog::Car& c : catalog->cars()) {
        gt3r::PickerCar e = entry(c);
        if (e.mod) e.name += " (mod)";
        list_.push_back(std::move(e));
    }
    std::stable_sort(list_.begin() + ptrdiff_t(disc), list_.end(), [](const gt3r::PickerCar& a, const gt3r::PickerCar& b) { return a.name < b.name; });
    known_.resize(list_.size());
}

std::string LobbyCars::key(int i) const {
    if (!has(i)) return {};
    const gt3r::PickerCar& e = list_[size_t(i)];
    return e.garage >= 0 ? "garage" + std::to_string(garage_[size_t(e.garage)].slot) + "." + e.label : e.label;
}

int LobbyCars::find(const std::string& k) const {
    for (int i = 0; i < count(); ++i)
        if (key(i) == k) return i;
    return -1;
}

int LobbyCars::find_disc(const std::string& label) const {
    for (int i = 0; i < count(); ++i)
        if (list_[size_t(i)].garage < 0 && list_[size_t(i)].label == label) return i;
    return -1;
}

net::CarChoice LobbyCars::choice(int i, int paint) const {
    net::CarChoice c;
    if (!has(i)) return c;
    const gt3r::PickerCar& e = list_[size_t(i)];
    if (e.garage >= 0) return garage_[size_t(e.garage)].choice;
    c.label = e.label, c.paint = u8(std::clamp(catalog_->pick(e.label, paint), 0, 127));
    return c;
}

const net::CarFacts& LobbyCars::facts(int i) const {
    std::optional<net::CarFacts>& f = known_[size_t(i)].facts;
    if (!f) f = builder_ ? builder_->facts(choice(i, 0)) : net::CarFacts{};
    return *f;
}
const std::pair<int, int>& LobbyCars::figures(int i) const {
    std::optional<std::pair<int, int>>& f = known_[size_t(i)].figures;
    if (!f) {
        const net::CarChoice c = choice(i, 0);
        f = builder_ ? std::pair{builder_->power(c), builder_->weight(c)} : std::pair{0, 0};
    }
    return *f;
}
int LobbyCars::power(int i) const { return figures(i).first; }
int LobbyCars::weight(int i) const { return figures(i).second; }

const std::vector<int>& LobbyCars::tires(int i) const {
    std::optional<std::vector<int>>& t = known_[size_t(i)].tires;
    if (!t) t = builder_ ? builder_->tire_choices(choice(i, 0)) : std::vector<int>{};
    return *t;
}
std::vector<int> LobbyCars::tires(int i, u16 mask) const {
    std::vector<int> out;
    if (has(i))
        for (int k : tires(i))
            if ((mask >> k) & 1) out.push_back(k);
    return out;
}

bool LobbyCars::favorite(const std::string& label) const { return std::find(favorites_.begin(), favorites_.end(), label) != favorites_.end(); }

std::string LobbyCars::problem(int i, const net::LobbyLimits& rules, float unit, const std::string& unit_name) const {
    if (!has(i)) return tr("no such car", "无此车辆", "無此車輛", "車両が見つかりません");
    const gt3r::PickerCar& e = list_[size_t(i)];
    if (!rules.any_car && e.garage < 0 && !favorite(e.label)) return tr("favorite cars only", "仅限收藏车辆", "僅限收藏車輛", "お気に入り車のみ");
    if (rules.tires != net::kAllTires && tires(i, rules.tires).empty()) return tr("none of its tires are allowed", "该车无合规轮胎", "該車無合規輪胎", "許可されたタイヤがありません");
    net::LobbyLimits r = rules;
    r.tires = net::kAllTires;
    if (std::string why = tr_facts_problem(facts(i), r); !why.empty()) return why;
    return r.max_power ? tr_power_problem(power(i), r, unit, unit_name) : std::string();
}

void LobbyCars::warm(double ms) {
    const Uint64 until = SDL_GetTicksNS() + Uint64(ms * 1e6);
    for (; warmed_ < count() && SDL_GetTicksNS() < until; ++warmed_) facts(warmed_), tires(warmed_), figures(warmed_);
}

// ---- The settings page's sheet

menu::SaveEditor& LobbyTuning::editor() {
    if (!editor_) {
        gt3r::Vfs* vfs = app_.vfs();
        editor_ = std::make_unique<menu::SaveEditor>([vfs](const std::string& path) { return vfs->read(path); }, menus_config(app_, "boot"));
        editor_->start(menu::GameState{});
    }
    return *editor_;
}

bool LobbyTuning::open(const std::string& label, const sim::Equipment& equipment) {
    settings_.clear();
    try {
        menu::SaveEditor& e = editor();
        if (slot_ < 0 || label != label_) {
            if (slot_ >= 0) e.remove_car(slot_);
            slot_ = e.add_car(label, 0), label_ = label;
        }
        if (slot_ < 0) return false;
        e.set_sheet_bytes(slot_, equipment.bytes);
        settings_ = e.settings(slot_);
    } catch (const std::exception& err) {
        LOG_WARN("Online: the settings of %s: %s", label.c_str(), err.what());
        clear();
        return false;
    }
    return true;
}

bool LobbyTuning::change(size_t k, int steps) {
    if (slot_ < 0 || k >= settings_.size()) return false;
    const menu::SaveEditor::Setting s = settings_[k];
    const s32 v = std::clamp(s.value + steps, s.lo, s.hi);
    if (v == s.value) return false;
    editor_->set_setting(slot_, s, v);
    settings_ = editor_->settings(slot_);
    return true;
}

std::optional<sim::Equipment> LobbyTuning::equipment() {
    if (slot_ < 0) return std::nullopt;
    const std::vector<u8> b = editor_->sheet_bytes(slot_);
    sim::Equipment eq;
    if (b.size() != eq.bytes.size()) return std::nullopt;
    std::copy(b.begin(), b.end(), eq.bytes.begin());
    return eq;
}

// ---- Localized rule names & diagnostics

const char* tr_type_rule_name(int type) {
    if (ui_lang() == UiLang::En) return net::type_rule_name(type);
    switch (type) {
    case 0: return tr("any", "不限", "不限", "制限なし");
    case 1: return tr("production", "量产车", "量產車", "市販車");
    case 2: return tr("race", "赛车", "賽車", "レーシングカー");
    case 3: return tr("tuned", "改装车", "改裝車", "チューンドカー");
    case 4: return tr("concept", "概念车", "概念車", "コンセプトカー");
    default: return "?";
    }
}

const char* tr_drive_rule_name(int drive) {
    if (drive == 0) return tr("any", "不限", "不限", "制限なし");
    return net::drive_rule_name(drive);
}

const char* tr_aspiration_rule_name(int aspiration) {
    if (ui_lang() == UiLang::En) return net::aspiration_rule_name(aspiration);
    switch (aspiration) {
    case 0: return tr("any", "不限", "不限", "制限なし");
    case 1: return tr("naturally aspirated", "自然吸气", "自然進氣", "自然吸気");
    case 2: return tr("turbo", "涡轮增压", "渦輪增壓", "ターボ");
    case 3: return tr("supercharged", "机械增压", "機械增壓", "スーパーチャージャー");
    default: return "?";
    }
}

const char* tr_cpu_skill_name(int skill) {
    if (ui_lang() == UiLang::En) return net::cpu_skill_name(skill);
    switch (skill) {
    case 0: return tr("Beginner", "新手", "新手", "ビギナー");
    case 1: return tr("Professional", "专业", "專業", "プロ");
    case 2: return tr("Extreme", "极限", "極限", "エクストリーム");
    default: return net::cpu_skill_name(skill);
    }
}

namespace {

std::string tr_power_text(int ps, float unit, const std::string& name) {
    return std::to_string(int(float(ps) * unit + 0.5f)) + " " + name;
}

} // namespace

std::string tr_limits_summary(const net::LobbyLimits& r, float unit, const std::string& unit_name) {
    if (ui_lang() == UiLang::En) return net::limits_summary(r, unit, unit_name);
    std::string out;
    const char* sep = tr(", ", "、", "、", "・");
    auto add = [&](const std::string& s) { out += (out.empty() ? "" : sep) + s; };
    if (!r.any_car) add(tr("favorites", "收藏车辆", "收藏車輛", "お気に入り"));
    if (r.type) add(tr_type_rule_name(r.type));
    if (r.drive) add(tr_drive_rule_name(r.drive));
    if (r.aspiration) add(tr_aspiration_rule_name(r.aspiration));
    if (!r.garage_cars) add(tr("stock", "原厂车", "原廠車", "ノーマル車"));
    if (r.stock_settings) add(tr("stock settings", "原厂调校", "原廠調校", "ノーマル設定"));
    if (r.max_power) {
        const std::string pw = tr_power_text(r.max_power, unit, unit_name);
        add(ui_lang() == UiLang::Ja ? pw + "以下" : std::string(tr("at most ", "不超过 ", "不超過 ", "")) + pw);
    }
    if (!r.mods) add(tr("no mod cars", "禁Mod车", "禁Mod車", "Mod車不可"));
    return out.empty() ? std::string(tr("any car", "不限车辆", "不限車輛", "車両制限なし")) : out;
}

std::string tr_facts_problem(const net::CarFacts& f, const net::LobbyLimits& r) {
    if (ui_lang() == UiLang::En) return net::facts_problem(f, r);
    if (!r.mods && f.mod) return tr("mod cars are not allowed", "不允许 Mod 车辆", "不允許 Mod 車輛", "Mod車両は使用不可");
    if (!f.known) return {};
    if (r.type && f.category + 1 != r.type)
        return ui_lang() == UiLang::Ja ? std::string(tr_type_rule_name(r.type)) + "のみ参加可能"
                                       : std::string(tr("only ", "仅限", "僅限", "")) + tr_type_rule_name(r.type);
    if (r.drive && f.drive != r.drive) {
        std::string s = ui_lang() == UiLang::Ja ? std::string(tr_drive_rule_name(r.drive)) + "車のみ参加可能"
                                                : std::string(tr("only ", "仅限 ", "僅限 ", "")) + tr_drive_rule_name(r.drive) + tr(" cars", " 车辆", " 車輛", "");
        if (f.drive) s += std::string(tr(" (this is ", "（当前为 ", "（目前為 ", "（この車は")) + tr_drive_rule_name(f.drive) + tr(")", "）", "）", "）");
        return s;
    }
    if (r.aspiration && f.aspiration != r.aspiration)
        return ui_lang() == UiLang::Ja ? std::string(tr_aspiration_rule_name(r.aspiration)) + "のみ参加可能"
                                       : std::string(tr("only ", "仅限", "僅限", "")) + tr_aspiration_rule_name(r.aspiration) + tr(" cars", "车辆", "車輛", "");
    if (!r.garage_cars && f.tuned) return tr("tuned garage cars are not allowed (stock cars only)", "不允许改装车库车（仅限原厂车）", "不允許改裝車庫車（僅限原廠車）", "チューン済みガレージ車不可（ノーマル車のみ）");
    if (r.stock_settings && f.settings_changed) return tr("changed settings are not allowed (stock settings only)", "不允许修改调校（仅限原厂设定）", "不允許修改調校（僅限原廠設定）", "セッティング変更不可（ノーマル設定のみ）");
    for (int k : f.tires)
        if (k >= 0 && !((r.tires >> k) & 1)) return tr("its tires are not allowed", "当前轮胎不符合规则", "目前輪胎不符合規則", "装着タイヤが許可されていません");
    return {};
}

std::string tr_power_problem(int ps, const net::LobbyLimits& r, float unit, const std::string& unit_name) {
    if (ui_lang() == UiLang::En) return net::power_problem(ps, r, unit, unit_name);
    if (!r.max_power || ps <= int(r.max_power)) return {};
    const std::string cur = tr_power_text(ps, unit, unit_name);
    const std::string lim = tr_power_text(r.max_power, unit, unit_name);
    if (ui_lang() == UiLang::Ja) return cur + "は上限(" + lim + ")を超えています";
    return cur + tr(" is over the ", " 超出上限 ", " 超出上限 ", "") + lim;
}

} // namespace gt4r
