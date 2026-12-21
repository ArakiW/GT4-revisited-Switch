// Developer tools' Car wheel texture choice: the cars whose showroom wheels keep their own texture in races, kept in the save
// folder so it can be shared (settings/wheel_choice.h); every other car's showroom wheel takes its race wheel's colors
// (race/rim_texture_transfer.h). Add a car opens the car list; a car on the list, chosen, comes off it. Read as a race loads.

#include "gt4r/app/app.h"
#include "gt4r/app/car_picker.h"
#include "gt4r/app/page.h"
#include "gt4r/app/ui_lang.h"
#include "gt4r/settings/wheel_choice.h"

#include "base/config.h"

#include <algorithm>

namespace gt4r {

namespace {

class WheelChoiceScreen : public Screen {
public:
    void update(App& app, double) override {
        if (!loaded_) list_ = settings::load_wheel_choice(app.save_dir()), loaded_ = true;
        if (built_ != changes_) build(app); // (first, and after the list changed here or in the car picker)
        if (app.menu().pressed(PadButton::Triangle)) return app.pop();
        rows_.update(app);
        if (built_ != changes_) build(app);
    }

    void render(App& app, Ui& ui) override {
        page_header(app, ui, tr("CAR WHEEL TEXTURE CHOICE", "车轮贴图选项", "車輪貼圖選項", "ホイールテクスチャ選択"), "");
        float y = 30;
        const char* title_text = tr("The cars on this list keep their showroom wheels' own texture in races. Choose a car on the list to take it off.",
                                    "此名单中的车辆在比赛中会保留展厅轮毂原始贴图。选择列表中的车辆可将其移出。",
                                    "此名單中的車輛在比賽中會保留展廳輪圈原始貼圖。選擇列表中的車輛可將其移出。",
                                    "この一覧の車種はレース中もショールーム用ホイールテクスチャを維持します。選択すると解除されます。");
        for (const std::string& line : Ui::wrap(title_text, 600)) ui.text(20, y, line, colors::kText), y += 12;
        ui.text(20, y + 2,
                Ui::elide(error_.empty() ? std::string(tr("Kept in the save folder: ", "保存于存档目录：", "儲存於存檔目錄：", "セーブフォルダに保存：")) + std::string(settings::kWheelChoiceFile) : error_, 600),
                error_.empty() ? colors::kDim : colors::kBad);
        y += 14;
        rows_.render(ui, {20, y + 8, 600, gt3r::Ui::kHeight - (y + 8) - 30});
        ui.footer(rows_.hint() + tr("  {Triangle}: back", "  {Triangle}: 返回", "  {Triangle}: 返回", "  {Triangle}: 戻る"));
    }

private:
    void build(App& app) {
        App* a = &app;
        const auto change = [this, a](const std::function<void(std::vector<std::string>&)>& f) {
            list_ = settings::load_wheel_choice(a->save_dir()); // (as the file is now)
            f(list_);
            ++changes_;
            std::shared_ptr<CarCatalog> cars = a->vfs() ? CarCatalog::of(*a) : nullptr;
            error_ = settings::save_wheel_choice(a->save_dir(), list_, [&cars](const std::string& l) { return cars ? cars->name(l) : std::string(); })
                         ? std::string()
                         : std::string(tr("Could not write ", "无法写入 ", "無法寫入 ", "書き込み失敗：")) + std::string(settings::kWheelChoiceFile);
        };
        built_ = changes_;
        rows_.rows.clear();
        PageRow& add = rows_.action(tr("Add a car", "添加车辆", "新增車輛", "車種を追加"),
                                    list_.empty() ? "" : tr_count(list_.size(), "on the list", "on the list", "辆在名单中", "輛在名單中", "台登録済み"),
                                    tr("choose a car from the car list", "从车辆列表选择", "從車輛列表選擇", "車種リストから選択"),
                                    [a, change] {
                                        CarPickerOptions o;
                                        o.title = tr("A car that keeps its showroom wheel texture", "选择保留展厅轮毂贴图的车辆", "選擇保留展廳輪圈貼圖的車輛", "ショールームホイール維持車種");
                                        o.colors = false;
                                        a->push(make_car_picker(*a, CarCatalog::of(*a), o, [change](const PickedCar& c) {
                                            change([&](std::vector<std::string>& list) {
                                                const std::string l = gt3r::to_lower(c.label);
                                                if (!std::binary_search(list.begin(), list.end(), l)) list.insert(std::lower_bound(list.begin(), list.end(), l), l);
                                            });
                                        }));
                                    });
        add.enabled = app.vfs() != nullptr;
        std::shared_ptr<CarCatalog> cars = app.vfs() ? CarCatalog::of(app) : nullptr;
        for (const std::string& label : list_)
            rows_.action(cars ? cars->name(label) : label, label, tr("remove it from the list", "从列表移除", "從列表移除", "リストから削除"), [change, label] {
                change([&](std::vector<std::string>& list) { std::erase(list, label); });
            });
        if (!app.video().showroom_wheels)
            rows_.info(tr("Showroom wheels in races are off (Settings, Display): this list is used when they are on.",
                          "“比赛中启用展厅轮毂”（系统设置 → 画面）当前未开启，开启后此名单才会生效。",
                          "「比賽中啟用展廳輪圈」（系統設定 → 畫面）目前未開啟，開啟後此名單才會生效。",
                          "「レース中のショールームホイール」がオフです（設定→表示）。オンにすると適用されます。"),
                       "");
    }

    PageRows rows_;
    std::vector<std::string> list_;
    bool loaded_ = false;
    size_t changes_ = 1, built_ = 0; // (the list's changes, and the one the rows were built from)
    std::string error_;
};

} // namespace

std::unique_ptr<Screen> make_wheel_choice_screen() { return std::make_unique<WheelChoiceScreen>(); }

} // namespace gt4r
