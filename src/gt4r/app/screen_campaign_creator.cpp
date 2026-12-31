#include "gt4r/app/screen_campaign_creator.h"
#include "gt4r/app/campaign_creator.h"

#include "gt4r/formats/db/mod_events.h"
#include "gt4r/save/codec.h"
#include "gt4r/save/host_files.h"
#include "base/file.h"
#include "vfs/vfs.h"

#include <algorithm>
#include <charconv>
#include <cctype>

namespace gt4r::campaign {

std::string credits(s64 value) {
    auto s = std::to_string(value);
    for (int i = int(s.size()) - 3; i > 0; i -= 3) s.insert(size_t(i), ",");
    return s + " Cr.";
}

std::string display_name(std::string text) {
    std::replace(text.begin(), text.end(), '_', ' ');
    if (!text.empty()) text.front() = char(std::toupper((unsigned char)text.front()));
    return text;
}

void remove_section(Ini& ini, const std::string& section) {
    std::erase_if(ini.sections(), [&](const auto& s) { return s.name == section; });
}

Creator::Creator(App& app) : app_(app), catalog_(app.campaigns().catalog()) {
    if (!app.db()) throw FormatError(tr("The car and race database could not be read.", "无法读取车辆与赛事数据库。", "無法讀取車輛與賽事資料庫。", "車種・レースデータベースを読み込めませんでした。"));
    reload();
    open(Page::List, tr("Campaign creator", "生涯模式编辑器", "生涯模式編輯器", "キャンペーン作成"));
    if (installed_.empty()) new_campaign();
}

void Creator::say(std::string text, bool bad) {
    note_ = std::move(text), bad_ = bad;
}

const Ini& Creator::document(const std::string& path) {
    auto [it, fresh] = documents_.try_emplace(path);
    if (fresh) it->second = draft_->open(path);
    return it->second;
}

void Creator::reload() {
    documents_.clear();
    refresh_ = false;
    cars_ = CarCatalog::of(app_);
    if (mods_seen_ != app_.mods_generation() || makers_.empty()) {
        course_.reset();
        car_preview_.reset();
        makers_.clear();
        for (const auto& car : cars_->cars())
            if (!car.maker.empty()) makers_.try_emplace(car.maker_key, car.maker);
    }
    mods_seen_ = app_.mods_generation();
    installed_ = app_.campaigns().installed();
    if (!draft_) return;
    const auto it = std::find_if(installed_.begin(), installed_.end(), [this](const auto& m) { return m.root == draft_->manifest.root; });
    if (it == installed_.end() || it->id != draft_->manifest.id) {
        pages_.clear();
        typed_ = {}, picked_ = {}, question_ = {};
        draft_.reset(), career_.reset();
        open(Page::List, tr("Campaign creator", "生涯模式编辑器", "生涯模式編輯器", "キャンペーン作成"));
        return say(tr("Campaign removed or replaced. Check Mods.", "生涯方案已被移除或替换，请前往 Mod 页面查看。", "生涯方案已被移除或替換，請前往 Mod 頁面查看。", "キャンペーンが削除または置換されました。Modを確認してください。"), true);
    }
    draft_->manifest = *it;
    career_ = app_.campaigns().read(*it);
    std::string error;
    if (draft_->link_mods(*career_, error)) {
        const auto packs = join({career_->undeclared.begin(), career_->undeclared.end()});
        reload();
        say(std::string(tr("Added required mods. ", "已自动关联所需 Mod：", "已自動關聯所需 Mod：", "必須Modを追加しました: ")) + packs);
    } else if (!error.empty()) say(error, true);
}

void Creator::open(Page page, std::string title, std::string id, std::string key) {
    say({});
    pages_.emplace_back(page, std::move(title), std::move(id), std::move(key));
}

void Creator::back() {
    say({});
    if (pages_.size() <= 1 || (pages_.back().page == Page::Create && installed_.empty())) return app_.pop();
    auto& parent = pages_[pages_.size() - 2];
    if (pages_.back().page == Page::Overview) {
        parent.focus_id = draft_->manifest.root;
        draft_.reset(), career_.reset();
    } else if (parent.page == Page::Hall && pages_.back().page == Page::Event) {
        parent.focus_id = pages_.back().id;
    } else if (parent.page == Page::Dealer && pages_.back().page == Page::Offer) {
        parent.focus_id = pages_.back().key;
    }
    pages_.pop_back();
}

PageRow& Creator::button(PageRows& r, std::string label, std::string value, std::string hint, Action action) {
    // A row callback can leave the page that owns the row. Defer it until
    // PageRows has finished dispatching the input.
    return r.action(std::move(label), std::move(value), std::move(hint), [this, action = std::move(action)] { next_ = action; });
}

void Creator::choose(std::string title, Options options, Set set) {
    if (options.empty()) return say(tr("No choices are available here.", "当前没有可选项。", "目前沒有可選項。", "選択肢がありません。"), true);
    choices_ = std::move(options), picked_ = std::move(set), filter_.clear();
    open(Page::Pick, std::move(title));
    pages_.back().rows.selected = 1;
}

void Creator::pick(PageRows& r) {
    button(r, tr("Search", "搜索筛选", "搜尋篩選", "検索"),
           filter_.empty() ? tr("All", "全部", "全部", "すべて") : filter_,
           tr("filter by name or ID", "按名称或 ID 过滤", "依名稱或 ID 篩選", "名前またはIDで絞り込み"), [this] {
        type(tr("Search", "搜索", "搜尋", "検索"), filter_, [this](auto value) { filter_ = std::move(value), pages_.back().rows.selected = 1; });
    });
    const auto query = gt3r::to_lower(filter_);
    for (const auto& [id, name] : choices_) {
        if (!query.empty() && gt3r::to_lower(name + " " + id).find(query) == std::string::npos) continue;
        button(r, name, "", tr("choose", "选择", "選擇", "選択"), [this, id] {
            auto done = std::exchange(picked_, {});
            back();
            done(id);
        });
    }
    if (r.rows.size() == 1)
        r.info(tr("No matches", "无匹配结果", "無相符結果", "一致なし"),
               tr("Clear the search to see everything.", "清空搜索即可显示全部条目。", "清除搜尋即可顯示全部條目。", "検索をクリアするとすべて表示されます。"));
}

void Creator::type(std::string title, std::string now, Set set, bool numeric) {
    label_ = std::move(title), typed_ = std::move(set);
    field_.open(app_, label_, tr("Done", "完成", "完成", "完了"), std::move(now), false, numeric ? TextField::Layout::Number : TextField::Layout::Text);
}

void Creator::number(std::string title, int now, int lo, int hi, std::function<void(int)> set) {
    type(std::move(title), now < 0 ? "" : std::to_string(now), [this, lo, hi, set = std::move(set)](const auto& s) {
        int value = 0;
        const auto end = s.data() + s.size();
        const auto result = std::from_chars(s.data(), end, value);
        if (result.ec != std::errc{} || result.ptr != end || value < lo || value > hi)
            return say(std::string(tr("Enter a number from ", "请输入 ", "請輸入 ", "")) + std::to_string(lo) +
                           tr(" to ", " 到 ", " 到 ", "〜") + std::to_string(hi) + tr(".", " 之间的数字。", " 之間的數字。", " の数値を入力してください。"), true);
        set(value);
    }, true);
}

void Creator::car(std::string title, std::string current, std::function<void(PickedCar)> chosen, bool paints) {
    CarPickerOptions options;
    options.title = std::move(title), options.colors = paints, options.now.label = std::move(current);
    options.factory_only = true;
    app_.push(make_car_picker(app_, cars_, std::move(options), std::move(chosen)));
}

bool Creator::apply(Draft::Edit edit) {
    std::string error;
    if (!draft_->apply(edit, error)) {
        say(error, true);
        return false;
    }
    refresh_ = true;
    say(tr("Saved", "已保存", "已儲存", "保存しました"), false);
    return true;
}

bool Creator::write(const std::string& path, const Ini& doc) { return apply({{path, doc.serialize()}}); }

bool Creator::set(const std::string& path, const std::string& section, const std::string& key, const std::optional<std::string>& value) {
    auto doc = draft_->open(path);
    if (value) doc.set(section, key, *value);
    else {
        doc.remove(section, key);
        if (section == "awards" && doc.find(section) && doc.find(section)->entries.empty()) remove_section(doc, section);
    }
    return write(path, doc);
}

void Creator::undo(PageRows& rows) {
    if (draft_->can_undo())
        button(rows, tr("Undo last change", "撤销上一步修改", "復原上一步修改", "直前の変更を戻す"), "",
               tr("restore the previous files", "恢复修改前的文件状态", "恢復修改前的檔案狀態", "前の状態に戻す"), [this] {
            std::string error;
            if (!draft_->undo(error)) return say(error, true);
            refresh_ = true;
            say(tr("Previous change undone.", "已撤销上一步修改。", "已復原上一步修改。", "直前の変更を取り消しました。"));
        });
}

void Creator::text_row(PageRows& r, const std::string& title, const std::string& path, const std::string& section,
                       const std::string& key, const std::string& value, const std::string& fallback) {
    button(r, title, value.empty() ? fallback : value, tr("edit", "编辑", "編輯", "編集"), [=, this] {
        type(title, value, [=, this](std::string text) {
            if (text.empty() && key == "name") return say(tr("Choose a campaign name.", "请输入生涯方案名称。", "請輸入生涯方案名稱。", "キャンペーン名を入力してください。"), true);
            set(path, section, key, text.empty() ? std::nullopt : std::optional(text));
        });
    });
}

void Creator::update(App& app, double dt) try {
    // A ZIP dropped on a page opens Mods over the editor. Its choice lists
    // can refer to cars or sources that were removed or reordered there.
    const bool changed = mods_seen_ != app.mods_generation();
    if (changed) {
        if (pages_.back().page == Page::Pick) back();
        pages_.back().rows.close_choices();
        question_ = {};
    }
    if (std::exchange(returning_, false) || refresh_ || changed) reload();
    if (changed && source_ == Template::Campaign && std::none_of(installed_.begin(), installed_.end(), [this](const auto& m) {
            return m.id == parent_ && m.problem.empty();
        })) source_ = Template::Disc, parent_.clear();
    if (question_.open()) question_.update(app);
    else if (field_.active()) {
        const auto result = field_.update(app);
        if (result == TextField::Result::Done) {
            auto done = std::exchange(typed_, {});
            const std::string text(gt3r::trim(field_.text));
            if (text.find_first_of("\r\n") != text.npos) say(tr("Enter one line.", "请仅输入单行文本。", "請僅輸入單行文字。", "1行で入力してください。"), true);
            else if (done) done(text);
        }
    } else if (export_.waiting()) {
        std::string path, error;
        if (export_.take(path, error)) {
            if (!error.empty()) say(error, true);
            else if (!path.empty()) export_file(path);
        }
    } else {
        auto& p = pages_.back();
        build(p);
        // A picker or event editor can return just before render. Keep the
        // selection until update has reloaded and built the new list.
        p.focus_id.clear();
        if (!p.rows.choosing()) {
            p.details.tick(dt);
            for (const auto& action : app.pointer()) p.details.input(action);
        }
        const auto selected = p.rows.selected;
        const auto done = p.rows.update(app);
        if (p.rows.selected != selected || done.changed) p.details.jump(0);
        if (next_) {
            auto run = std::exchange(next_, {});
            say({});
            run();
        } else if (!done.consumed && app.menu().pressed(PadButton::Triangle)) back();
    }
    if (refresh_) reload();
} catch (const std::exception& e) {
    next_ = {};
    say(e.what(), true);
}

void Creator::render(App& app, Ui& ui) {
    if (field_.keyboard_open()) {
        page_header(app, ui, tr("Campaign creator", "生涯模式编辑器", "生涯模式編輯器", "キャンペーン作成"), label_);
        return field_.draw(ui);
    }
    auto& p = pages_.back();
    build(p);
    const std::string_view name = draft_ ? std::string_view(draft_->manifest.name)
                                         : p.page == Page::Create ? std::string_view(tr("Campaign creator", "生涯模式编辑器", "生涯模式編輯器", "キャンペーン作成"))
                                                                  : std::string_view(catalog_->disc.key);
    page_header(app, ui, page_title(p, ui), name);
    auto area = gt3r::menu_body(ui);
    if (field_.active()) area = gt3r::menu_message(ui, area, label_ + "    " + field_.text + "_");
    else if (export_.waiting()) area = gt3r::menu_message(ui, area, tr("Choose where to save the ZIP.", "请选择 ZIP 导出保存位置。", "請選擇 ZIP 匯出儲存位置。", "ZIPの保存先を選択してください。"));
    else if (!note_.empty()) area = gt3r::menu_message(ui, area, note_, bad_);
    else if (p.page == Page::Overview && career_ && !career_->playable()) area = gt3r::menu_message(ui, area, career_->error(), true);
    const float width = area.w >= 600 ? std::min(area.w * .39f, 378.0f) : 0;
    area.w -= width;
    const gt3r::UiRect details{area.right(), area.y, width, area.h};
    if (p.page == Page::Create) {
        // Keep the primary action outside the scrolling form, with the same
        // selection and hit testing as the other controls.
        const float height = ui.touch() ? 48 : 42;
        const int submit = int(p.rows.rows.size()) - 1;
        ui.fill(area.x, area.y, area.w, area.h, ui.palette().paper);
        float content = 0;
        for (int i = 0; i < submit; ++i) content += p.rows.rows[size_t(i)].selectable() ? ui.row_height() : std::min(27.f, ui.row_height());
        area.h = std::max(0.f, std::min(area.h - height - 6, content));
        const gt3r::UiRect action{area.x + 10, area.bottom() + 6, area.w - 20, height};
        p.rows.render(ui, area, true, submit, action);
    } else p.rows.render(ui, area);
    if (width) draw_details(p, ui, details);
    ui.footer(p.rows.hint() + tr("   {Triangle} Back", "   {Triangle} 返回", "   {Triangle} 返回", "   {Triangle} 戻る"));
    p.rows.overlay(ui);
    if (question_.open()) question_.render(ui);
}

void Creator::build(Panel& p) {
    auto& r = p.rows;
    r.rows.clear();
    preview_ = {p.page, p.id, p.key};
    switch (p.page) {
    case Page::List: return list(r);
    case Page::Create: return setup(r);
    case Page::Overview: return overview(r);
    case Page::Settings: return settings(r);
    case Page::Summary: return summary(r);
    case Page::Check: return check(r);
    case Page::Pick: return pick(r);
    case Page::Gate: return build_gate(r);
    case Page::Halls: case Page::Hall: case Page::Event: case Page::Round: case Page::Overrides: case Page::Sources: return event_pages(p);
    case Page::Progression: case Page::Licenses: case Page::Missions: case Page::Milestones: case Page::Reward: return progression_pages(p);
    default: return dealer_pages(p);
    }
}

void Creator::new_campaign() {
    source_ = Template::Disc, name_ = tr("My campaign", "我的自定义生涯", "我的自訂生涯", "マイキャンペーン"), id_ = "my_campaign", parent_.clear();
    custom_id_ = false;
    for (int n = 2; host::exists(app_.mods_dir() + "/" + id_); ++n) {
        name_ = std::string(tr("My campaign ", "我的自定义生涯 ", "我的自訂生涯 ", "マイキャンペーン ")) + std::to_string(n);
        id_ = "my_campaign_" + std::to_string(n);
    }
    open(Page::Create, tr("New campaign", "新建生涯方案", "新建生涯方案", "新規キャンペーン"));
}

void Creator::list(PageRows& r) {
    auto& p = pages_.back();
    button(r, tr("New campaign", "新建生涯方案", "新建生涯方案", "新規キャンペーン"), "",
           tr("Choose a starting point", "选择模板并创建自定义 GT 生涯", "選擇範本並建立自訂 GT 生涯", "ベースを選んで新規作成"), [this] { new_campaign(); });
    if (!installed_.empty()) r.heading(tr("Edit an installed campaign", "编辑已安装的生涯方案", "編輯已安裝的生涯方案", "導入済みキャンペーンを編集"));
    for (const auto& m : installed_) {
        auto& row = button(r, m.name, m.problem.empty() ? m.id : m.problem, tr("Open editor", "打开编辑", "開啟編輯", "編集を開く"), [this, m] { select_draft(m); });
        row.bad = !m.problem.empty();
        if (p.focus_id == m.root) p.focus_last();
        if (focused(r)) preview_.id = m.root;
    }
}

void Creator::setup(PageRows& r) {
    std::vector<std::string> options{
        tr("Current disc", "基于当前光盘原版", "基於目前光碟原版", "現在のディスクをベース"),
        tr("Empty campaign", "从空白生涯开始", "從空白生涯開始", "空のキャンペーン")};
    if (std::any_of(installed_.begin(), installed_.end(), [](const auto& m) { return m.problem.empty(); }))
        options.push_back(tr("Another campaign", "基于已有生涯方案", "基於已有生涯方案", "別キャンペーンをベース"));
    const bool compact = app_.ui().safe().w < 600;
    if (compact && source_ == Template::Disc)
        r.heading(std::string(tr("GT Mode    ", "GT 生涯模式    ", "GT 生涯模式    ", "GTモード    ")) +
                  tr_count(catalog_->events.size(), "event", "events", "场赛事", "場賽事", "イベント") + ", " +
                  tr_count(catalog_->stock.size(), "dealer list", "dealer lists", "个车行列表", "個車行列表", "ディーラー"));
    else r.heading(tr("GT Mode", "GT 生涯模式模板", "GT 生涯模式範本", "GTモード"));
    r.choice(tr("Starting point", "初始模板", "初始範本", "ベース"), options, size_t(source_), [this](size_t i) {
        source_ = Template(i);
        if (source_ == Template::Campaign && parent_.empty())
            for (const auto& m : installed_) if (m.problem.empty()) { parent_ = m.id; break; }
    });
    if (source_ == Template::Campaign) {
        Options bases;
        for (const auto& m : installed_) if (m.problem.empty()) bases.emplace_back(m.id, m.name);
        r.pick(tr("Base campaign", "父级生涯方案", "父級生涯方案", "ベースキャンペーン"), bases, parent_, [this](const auto& id) { parent_ = id; });
    }
    r.info(tr("Required disc", "依赖光盘", "依賴光碟", "対象ディスク"), catalog_->disc.key);
    r.heading(tr("Campaign details", "生涯方案信息", "生涯方案資訊", "キャンペーン情報"));
    button(r, tr("Name", "方案名称", "方案名稱", "名前"), name_, tr("Rename campaign", "修改名称", "修改名稱", "名前を変更"), [this] {
        type(tr("Campaign name", "生涯方案名称", "生涯方案名稱", "キャンペーン名"), name_, [this](const auto& title) {
            if (title.empty()) return say(tr("Choose a campaign name.", "请输入生涯方案名称。", "請輸入生涯方案名稱。", "キャンペーン名を入力してください。"), true);
            name_ = title;
            if (!custom_id_) id_ = db::mod_event_id(name_);
        });
    });
    button(r, tr("Campaign ID", "唯一标识符 (ID)", "唯一識別碼 (ID)", "キャンペーンID"), id_,
           tr("Set the permanent ID for this mod and its saves", "设定该 Mod 与独立存档的永久 ID", "設定該 Mod 與獨立存檔的永久 ID", "Modとセーブ用の固定IDを設定"), [this] {
        type(tr("Campaign ID", "生涯 ID", "生涯 ID", "キャンペーンID"), id_, [this](const auto& id) {
            if (valid_id(id)) id_ = id, custom_id_ = true;
            else say(tr("Use lower-case letters, numbers, dots, underscores or hyphens.", "仅支持小写字母、数字、点、下划线或连字符。", "僅支援小寫字母、數字、點、底線或連字號。", "小文字英数字、ドット、アンダースコア、ハイフンのみ使用可能。"), true);
        });
    });
    r.info(tr("Mod folder", "保存目录", "儲存目錄", "Modフォルダ"), "mods/" + id_);
    if (compact && source_ == Template::Campaign) r.info(tr("Required campaign", "依赖生涯", "依賴生涯", "必須キャンペーン"), parent_);
    button(r, tr("Create and edit campaign", "创建并进入编辑", "建立並進入編輯", "作成して編集する"), "",
           tr("Open the campaign editor", "生成生涯方案并开始定制", "產生生涯方案並開始自訂", "エディタを開く"), [this] { create_draft(); });
}

void Creator::create_draft() {
    std::string error;
    std::shared_ptr<const Resolved> base;
    if (source_ == Template::Campaign) {
        base = app_.campaigns().find(parent_, error);
        if (!base) return say(error, true);
    }
    for (const auto& m : installed_) if (m.id == id_) return say(tr("That campaign ID is already in use.", "该生涯 ID 已被占用，请换一个。", "該生涯 ID 已被佔用，請換一個。", "そのキャンペーンIDは既に使用されています。"), true);
    const auto created = create(app_.mods_dir(), id_, name_, *catalog_, source_, base.get(), error);
    if (!created) return say(error, true);
    app_.rescan_mods();
    reload();
    auto it = std::find_if(installed_.begin(), installed_.end(), [&](const auto& m) { return m.id == created->id; });
    if (it == installed_.end())
        return say(std::string(tr("Campaign created. Enable ", "方案已创建，请在「画质包/Mod」中启用 ", "方案已建立，請在「畫質包/Mod」中啟用 ", "作成しました。Mod画面で ")) +
                       id_ + tr(" in Mods to edit it.", " 后即可编辑。", " 後即可編輯。", " を有効にして編集してください。"), true);
    back();
    select_draft(*it);
}

void Creator::select_draft(const Manifest& m) {
    if (!m.problem.empty()) return say(m.problem, true);
    auto career = app_.campaigns().read(m);
    documents_.clear();
    draft_ = std::make_shared<Draft>(m);
    career_ = std::move(career);
    open(Page::Overview, tr("Edit campaign", "编辑生涯方案", "編輯生涯方案", "キャンペーン編集"));
}

void Creator::overview(PageRows& r) {
    const auto& c = *career_;
    const auto section = [&](Page page, const std::string& label, const std::string& value, const std::string& hint) {
        button(r, label, value, hint, [this, page, label] { open(page, label); });
        if (focused(r)) preview_ = {page};
    };
    r.heading(tr("GT Mode", "GT 生涯内容", "GT 生涯內容", "GTモード"));
    section(Page::Halls, tr("Events", "赛事大厅", "賽事大廳", "イベント"),
            tr_count(c.events.size(), "event", "events", "场赛事", "場賽事", "イベント"),
            tr("Edit halls, races, opponents and prizes", "编辑赛事大厅、赛道、对手与奖金奖品车", "編輯賽事大廳、賽道、對手與獎金獎品車", "ホール・レース・賞金を編集"));
    section(Page::Dealers, tr("Dealers", "品牌车行与二手车", "品牌車行與二手車", "ディーラー"),
            tr_count(c.dealers.size(), "stock list", "stock lists", "个车行列表", "個車行列表", "リスト"),
            tr("Edit stock, prices and used cars", "编辑在售车型、车价与每周二手车轮换", "編輯在售車型、車價與每週二手車輪換", "ラインナップ・価格・中古車を編集"));
    section(Page::Progression, tr("Progression", "进度与通关规则", "進度與通關規則", "進行ルール"),
            c.rules.disc ? tr("Disc rules", "沿用原盘规则", "沿用原碟規則", "ディスク基準") : tr("Open", "自由开放", "自由開放", "オープン"),
            tr("Edit new game settings, activities, milestone rewards and ending", "编辑初始资金、驾照/任务要求、里程碑奖车与结局", "編輯初始資金、駕照/任務要求、里程碑獎車與結局", "開始設定・ライセンス・達成報酬を編集"));
    r.heading(tr("Campaign", "方案管理", "方案管理", "キャンペーン"));
    section(Page::Settings, tr("Campaign details", "基础信息与依赖", "基礎資訊與依賴", "基本情報・依存関係"), c.manifest.id,
            tr("Edit name, version and requirements", "编辑名称、作者、版本号与依赖项", "編輯名稱、作者、版本號與依賴項", "名前・バージョン・依存Modを編集"));
    section(Page::Summary, tr("Review changes", "查看改动汇总", "查看改動彙總", "変更点を確認"),
            tr("Compared with disc", "与原盘对比", "與原碟對比", "ディスクとの差分"),
            tr("Review additions, edits and removals", "查看全部新增、修改与移除项", "查看全部新增、修改與移除項", "追加・変更・削除を確認"));
    undo(r);
    r.heading(tr("Test and export", "试玩与导出分享", "試玩與匯出分享", "テストと書き出し"));
    button(r, tr("Check campaign", "完整性检查", "完整性檢查", "キャンペーン検証"),
           c.playable() ? (c.notices.empty() ? tr("Ready", "一切就绪", "一切就緒", "準備完了") : tr("Warnings", "存在警告", "存在警告", "警告あり"))
                        : tr("Needs attention", "需要修复", "需要修復", "要修正"),
           tr("Check events, cars and unlocks", "检查缺失赛事、车辆与解锁条件", "檢查缺失賽事、車輛與解鎖條件", "イベント・車種・条件を検証"), [this] {
        refresh_ = true;
        open(Page::Check, tr("Campaign check", "完整性检查", "完整性檢查", "キャンペーン検証"));
    }).bad = !c.playable();
    if (focused(r)) preview_ = {Page::Check};
    button(r, tr("Test campaign", "试玩当前生涯", "試玩目前生涯", "テストプレイ"),
           tr("Temporary save", "使用临时存档", "使用暫存存檔", "一時セーブ"),
           tr("Start with RetroAchievements off", "不影响正式存档（自动关闭复古成就）", "不影響正式存檔（自動關閉復古成就）", "実績オフの一時セーブで起動"), [this] { test(); });
    if (focused(r)) preview_ = {Page::Overview, "test"};
    button(r, tr("Export ZIP", "导出 ZIP 分享包", "匯出 ZIP 分享包", "ZIPを書き出し"), c.manifest.id + ".zip",
           tr("Choose where to save the ZIP", "打包为可安装的 Mod 压缩包", "打包為可安裝的 Mod 壓縮包", "ZIPの保存先を選択"), [this] { share(); });
    if (focused(r)) preview_ = {Page::Overview, "export"};
}

void Creator::settings(PageRows& r) {
    const auto& m = draft_->manifest;
    r.info(tr("Campaign ID", "生涯 ID", "生涯 ID", "キャンペーンID"), m.id);
    text_row(r, tr("Name", "名称", "名稱", "名前"), kManifest, "campaign", "name", m.name);
    text_row(r, tr("Author", "作者", "作者", "作者"), kManifest, "campaign", "author", m.author, tr("None", "无", "無", "なし"));
    text_row(r, tr("Description", "简介", "簡介", "説明"), kManifest, "campaign", "description", m.description, tr("None", "无", "無", "なし"));
    text_row(r, tr("Campaign version", "版本号", "版本號", "バージョン"), kManifest, "campaign", "version", m.version);
    button(r, tr("Save version", "存档版本号", "存檔版本號", "セーブバージョン"), std::to_string(m.save_version),
           tr("change for incompatible updates", "仅在不兼容旧存档的更新时递增", "僅在不相容舊存檔的更新時遞增", "非互換更新時に変更"), [this] {
        number(tr("Save version", "存档版本号", "存檔版本號", "セーブバージョン"), draft_->manifest.save_version, 1, 999999, [this](int v) {
            if (v == draft_->manifest.save_version) return;
            question_.ask(tr("Change save version?", "确认修改存档版本号？", "確認修改存檔版本號？", "セーブバージョンを変更しますか？"),
                          {tr("Existing saves need the previous version to play.", "已有旧存档需要对应旧版本才能加载。", "已有舊存檔需要對應舊版本才能載入。", "既存セーブは旧バージョンが必要になります。")},
                          tr("Change", "确认修改", "確認修改", "変更"), tr("Cancel", "取消", "取消", "キャンセル"),
                          [this, v] { set(kManifest, "campaign", "save_version", std::to_string(v)); });
        });
    });
    r.heading(tr("Requirements", "依赖项", "依賴項", "依存関係"));
    button(r, tr("Supported discs", "支持的光盘", "支援的光碟", "対応ディスク"), join(m.discs),
           tr("Enter disc IDs separated by commas", "多个光盘 ID 用英文逗号分隔", "多個光碟 ID 用英文逗號分隔", "カンマ区切りでディスクIDを入力"), [this] {
        type(tr("Supported discs", "支持的光盘", "支援的光碟", "対応ディスク"), join(draft_->manifest.discs), [this](auto text) {
            auto probe = draft_->manifest;
            probe.discs = values(text);
            if (!probe.valid_targets()) return say(tr("Use exact disc keys, optionally followed by @revision.", "请填写正确的光盘标识（可选附带 @版本号）。", "請填寫正確的光碟識別碼（可選附帶 @版本號）。", "正しいディスクキーを指定してください。"), true);
            if (!probe.matches(catalog_->disc)) return say(tr("Keep the current disc in the list while editing.", "编辑期间请保留当前光盘在列表中。", "編輯期間請保留目前光碟在列表中。", "編集中は現在のディスクを含めてください。"), true);
            set(kManifest, "campaign", "discs", join(probe.discs));
        });
    });
    text_row(r, tr("Required mods", "依赖 Mod", "依賴 Mod", "必須Mod"), kManifest, "campaign", "requires_mods", join(m.mods), tr("None", "无", "無", "なし"));
    text_row(r, tr("Required campaigns", "依赖生涯", "依賴生涯", "必須キャンペーン"), kManifest, "campaign", "requires_campaigns", join(m.parents), tr("None", "无", "無", "なし"));
    text_row(r, tr("Required liveries", "依赖涂装", "依賴塗裝", "必須カラーリング"), kManifest, "campaign", "requires_liveries", join(m.liveries), tr("None", "无", "無", "なし"));
    undo(r);
}

void Creator::summary(PageRows& r) {
    std::set<std::string> kept, counters;
    r.heading(tr("Events", "赛事变动", "賽事變動", "イベント"));
    int changes = 0;
    std::set<std::string> bonuses;
    for (const auto& reward : career_->rules.rewards)
        if (const auto* e = career_->bonus_event(reward)) bonuses.insert(e->id);
    std::map<std::string, int> positions, original_order;
    std::map<std::string, const DiscEvent*> placements;
    for (const auto& e : catalog_->events) {
        placements[e.placement] = &e;
        original_order[e.placement] = positions[e.hall] += 10;
    }
    for (const auto& e : career_->events) {
        const auto it = placements.find(e.id);
        const bool added = it == placements.end();
        if (!added) kept.insert(e.id);
        const auto* prize = career_->disc_prize(e);
        if (!added && e.uses_original_codes() && e.original == it->second->code && e.hall == it->second->hall &&
            e.order == original_order.at(e.id) && !e.optional && !e.repeat_set && !e.gate_set && e.prize_gate.empty() &&
            !bonuses.count(e.id) && !(prize && career_->rules.award_changes.count(prize->id))) continue;
        ++changes;
        button(r, e.title(*catalog_), added ? tr("Added", "新增", "新增", "追加") : tr("Changed", "已修改", "已修改", "変更"),
               tr("edit", "编辑", "編輯", "編集"), [this, id = e.id] { open(Page::Event, id, id); });
        if (focused(r)) preview_ = {Page::Event, e.id};
    }
    for (const auto& e : catalog_->events) {
        if (kept.count(e.placement)) continue;
        ++changes;
        button(r, e.title, tr("Removed", "已移除", "已移除", "削除"),
               tr("restore reference", "点击恢复原盘赛事", "點擊恢復原碟賽事", "元に戻す"),
               [this, hall = e.hall, code = e.code, id = e.placement] { add_event(hall, "disc:" + code, id); });
    }
    if (!changes) r.info(tr("Disc events", "原盘赛事", "原碟賽事", "ディスクイベント"), tr("All present", "均保持原样", "均保持原樣", "変更なし"));
    r.heading(tr("Dealer stock", "车行库存变动", "車行庫存變動", "ディーラー在庫"));
    for (const auto& d : career_->dealers) {
        counters.insert(d.key());
        const auto* original = catalog_->dealer(d.key());
        if (original && d.gate.empty() && original->cars.size() == d.cars.size() &&
            std::equal(d.cars.begin(), d.cars.end(), original->cars.begin(),
                       [](const auto& o, const auto& label) { return !o.price && o.gate.empty() && o.car == label; })) continue;
        button(r, counter_name(d.maker, d.page), original ? tr("Changed", "已修改", "已修改", "変更") : tr("Added", "新增", "新增", "追加"),
               tr("Edit stock", "编辑库存", "編輯庫存", "在庫を編集"), [this, id = d.id] { open(Page::Dealer, id, id); });
        if (focused(r)) preview_ = {Page::Dealer, d.id};
    }
    for (const auto& d : catalog_->stock)
        if (!counters.count(d.id()))
            button(r, counter_name(d.maker, d.page), tr("Removed", "已移除", "已移除", "削除"),
                   tr("Restore stock list", "恢复车行列表", "恢復車行列表", "元に戻す"), [this, d] { add_dealer(d.maker, d.page, "disc:" + d.id()); });
    const auto& rules = career_->rules;
    r.info(tr("Used car schedule", "二手车轮换表", "二手車輪換表", "中古車スケジュール"),
           rules.used ? tr("Disc", "原盘轮换", "原碟輪換", "ディスク基準") : tr("Empty", "空车场", "空車場", "空"));
    r.info(tr("Custom weeks", "自定义周数", "自訂週數", "カスタム週"), std::to_string(rules.weeks.size()));
    r.heading(tr("Progression", "生涯进度规则", "生涯進度規則", "進行ルール"));
    button(r, tr("Progression rules", "进度规则", "進度規則", "進行ルール"),
           rules.disc ? tr("Disc rules", "沿用原盘规则", "沿用原碟規則", "ディスク基準") : tr("Open", "自由开放", "自由開放", "オープン"),
           tr("Edit progression", "编辑进度规则", "編輯進度規則", "進行ルールを編集"), [this] { open(Page::Progression, tr("Progression", "进度与通关规则", "進度與通關規則", "進行ルール")); });
    if (rules.credits) r.info(tr("Starting credits", "初始资金", "初始資金", "初期所持金"), credits(*rules.credits));
    if (!rules.disc_garage) r.info(tr("Starting garage", "初始车库", "初始車庫", "初期ガレージ"), tr("Empty", "空车库", "空車庫", "空"));
    if (!rules.transfer && !save::online_test_product(catalog_->disc.product))
        r.info(tr("Earlier save transfer", "前作存档继承", "前作存檔繼承", "過去作引き継ぎ"), tr("Off", "关闭", "關閉", "オフ"));
    const auto count = [](size_t shown, size_t total, size_t required) {
        return ui_lang() == UiLang::En
            ? std::to_string(shown) + " of " + std::to_string(total) + " offered, " + std::to_string(required) + " required"
            : std::string(tr("", "开放 ", "開放 ", "公開 ")) + std::to_string(shown) + "/" + std::to_string(total) +
                  tr("", "，必修 ", "，必修 ", "、必須 ") + std::to_string(required);
    };
    r.info(tr("Licenses", "驾照考试", "駕照考試", "ライセンス"), count(rules.licenses.size(), catalog_->licenses.size(), rules.required_licenses.size()));
    r.info(tr("Driving missions", "驾驶任务", "駕駛任務", "ドライビングミッション"), count(rules.missions.size(), catalog_->missions.size(), rules.required_missions.size()));
    for (const auto& s : rules.settings.sections())
        if (s.name.starts_with("hall:") || s.name.starts_with("license:") || s.name.starts_with("mission:") || s.name == "world")
            r.info(display_name(s.name), tr("Custom unlock", "自定义解锁条件", "自訂解鎖條件", "カスタム条件"));
    r.info(tr("Ending", "通关结局", "通關結局", "エンディング"),
           !rules.ending ? tr("Off", "关闭", "關閉", "オフ")
           : rules.settings.find("ending") ? tr("Custom", "自定义条件", "自訂條件", "カスタム")
           : rules.finish.empty() ? tr("100% completion", "100% 完成度", "100% 完成度", "達成率100%")
                                  : tr("World Championship", "世界锦标赛", "世界錦標賽", "ワールドチャンピオンシップ"));
    milestone_link(r);
    undo(r);
}

void Creator::check(PageRows& r) {
    const auto& c = *career_;
    r.info(tr("Status", "检查结果", "檢查結果", "ステータス"),
           c.playable() ? tr("Ready to play", "可正常游玩", "可正常遊玩", "プレイ可能") : tr("Fix the issues below", "请先修复以下问题", "請先修復以下問題", "下の問題を修正してください")).bad = !c.playable();
    button(r, tr("Check again", "重新检查", "重新檢查", "再検証"), "",
           tr("Reload and check the campaign", "重新加载并校验方案", "重新載入並校驗方案", "再読込して検証"), [this] { refresh_ = true; });
    if (!c.undeclared.empty())
        button(r, tr("Add required mods", "补全依赖 Mod", "補全依賴 Mod", "必須Modを追加"), join({c.undeclared.begin(), c.undeclared.end()}),
               tr("update campaign requirements", "写入方案依赖清单", "寫入方案依賴清單", "依存関係を更新"), [this] {
            std::string error;
            if (draft_->link_mods(*career_, error, true)) refresh_ = true;
            else if (!error.empty()) say(error, true);
        });
    if (!c.manifest.problem.empty()) r.info(tr("Campaign", "方案", "方案", "キャンペーン"), c.manifest.problem).bad = true;
    std::set<std::string> links;
    for (const auto& issue : c.notices) {
        r.heading(issue.file + (issue.field.empty() ? "" : "    " + issue.field));
        r.info(issue.warning ? tr("Warning", "警告", "警告", "警告") : tr("Error", "错误", "錯誤", "エラー"), issue.message).bad = !issue.warning;
        if (issue.file == kProgress && issue.field.starts_with("reward:")) {
            const auto it = std::find_if(c.rules.rewards.begin(), c.rules.rewards.end(), [&](const auto& r) { return "reward:" + r.id == issue.field; });
            if (it != c.rules.rewards.end()) {
                if (links.insert(issue.field).second)
                    reward_row(r, *it, c.bonus_event(*it) ? tr("Edit bonus car", "编辑附加奖车", "編輯附加獎車", "ボーナス車を編集")
                                                          : tr("Edit milestone reward", "编辑里程碑奖励", "編輯里程碑獎勵", "達成報酬を編集"));
                continue;
            }
        }
        if (!links.insert(issue.file).second) continue;
        if (issue.file == kManifest)
            button(r, tr("Campaign details", "基础信息与依赖", "基礎資訊與依賴", "基本情報"), "",
                   tr("edit requirements", "修改依赖项", "修改依賴項", "依存関係を編集"), [this] { open(Page::Settings, tr("Campaign details", "基础信息与依赖", "基礎資訊與依賴", "基本情報")); });
        else if (issue.file == kProgress && issue.field == "awards")
            milestone_link(r);
        else if (issue.file == kProgress)
            button(r, tr("Progression", "进度与通关规则", "進度與通關規則", "進行ルール"), "",
                   tr("edit rules", "修改进度规则", "修改進度規則", "ルールを編集"), [this] { open(Page::Progression, tr("Progression", "进度与通关规则", "進度與通關規則", "進行ルール")); });
        else if (issue.file.starts_with("used/"))
            button(r, tr("Weekly used cars", "每周二手车", "每週二手車", "週替わり中古車"), "",
                   tr("review the schedule", "查看二手车轮换表", "查看二手車輪換表", "スケジュールを確認"), [this] { open(Page::Used, tr("Weekly used cars", "每周二手车", "每週二手車", "週替わり中古車")); });
        else if (issue.file.starts_with("dealers/")) {
            for (const auto& d : c.dealers)
                if (d.file == issue.file)
                    button(r, tr("Edit stock", "编辑车行库存", "編輯車行庫存", "在庫を編集"), counter_name(d.maker, d.page),
                           tr("Review this dealer's cars", "查看该车行在售车辆", "查看該車行在售車輛", "車種を確認"), [this, id = d.id] { open(Page::Dealer, id, id); });
        } else {
            for (const auto& e : c.events) {
                if (e.file != issue.file && !(e.source.starts_with("local:") && issue.file == "definitions/" + e.source.substr(6) + ".ini")) continue;
                button(r, tr("Edit event", "编辑赛事", "編輯賽事", "イベントを編集"), e.title(*catalog_),
                       tr("Review this event", "查看该赛事配置", "查看該賽事設定", "イベントを確認"), [this, id = e.id] { open(Page::Event, id, id); });
                break;
            }
        }
    }
    if (c.playable() && c.notices.empty())
        r.info(tr("Checks", "校验结果", "校驗結果", "検証結果"), tr("No problems found", "未发现任何问题", "未發現任何問題", "問題なし"));
    undo(r);
}

void Creator::test() {
    reload();
    if (!career_) return;
    if (!career_->playable()) return open(Page::Check, tr("Campaign check", "完整性检查", "完整性檢查", "キャンペーン検証"));
    std::string error;
    auto launch = app_.campaigns().prepare(career_->manifest.id, "", true, error, true);
    if (!launch) return say(error, true);
    app_.push(make_career_screen(app_, std::move(*launch)));
}

void Creator::share() {
    reload();
    if (!career_) return;
    if (!career_->playable()) return open(Page::Check, tr("Campaign check", "完整性检查", "完整性檢查", "キャンペーン検証"));
    static const SDL_DialogFileFilter filters[] = {{"Campaign ZIP", "zip"}};
    export_.save_file(app_, filters, 1, career_->manifest.id + ".zip");
}

void Creator::export_file(const std::string& path) {
    reload();
    if (!career_) return;
    std::string error;
    const auto data = export_zip(*career_, error);
    if (!error.empty()) return say(error, true);
    if (!gt3r::write_host_file(path, data)) return say(tr("Could not save the ZIP.", "无法保存 ZIP 文件。", "無法儲存 ZIP 檔案。", "ZIPを保存できませんでした。"), true);
    say(tr("Exported. Install the ZIP from Mods.", "导出成功！可在「画质包/Mod」中安装此 ZIP。", "匯出成功！可在「畫質包/Mod」中安裝此 ZIP。", "書き出し完了。Mod画面からZIPを導入できます。"));
}

} // namespace gt4r::campaign

namespace gt4r {
std::unique_ptr<Screen> make_campaign_creator_screen(App& app) { return std::make_unique<campaign::Creator>(app); }
} // namespace gt4r
