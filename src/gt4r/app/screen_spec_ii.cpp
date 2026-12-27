// The full Spec II acknowledgment appears once per profile.

#include "gt4r/app/app.h"
#include "gt4r/app/page.h"
#include "gt4r/app/ui_lang.h"

#include "app/ui.h"

#include <array>
#include <memory>
#include <string>

namespace gt4r {

namespace {

constexpr char kAgreed[] = "agreed";

std::array<const char*, 4> spec_ii_notice_paragraphs() {
    return {
        tr("Gran Turismo 4 Spec II was originally created by TheAdmiester and the Spec II Mod contributors.",
           "《GT赛车4 Spec II》原版 Mod 由 TheAdmiester 及 Spec II Mod 贡献者共同创作。",
           "《跑車浪漫旅4 Spec II》原版 Mod 由 TheAdmiester 及 Spec II Mod 貢獻者共同創作。",
           "Gran Turismo 4 Spec II は TheAdmiester 氏および Spec II Mod 貢献者によって制作されました。"),
        tr("Spec II in GT4 Revisited is an independent implementation of the game, not an emulator. It runs an adaptation of the original mod, not the original code on the disc.",
           "GT4 Revisited 中的 Spec II 为独立引擎原生实现，并非模拟器；运行的是对原版 Mod 的适配版本，而非光盘原始代码。",
           "GT4 Revisited 中的 Spec II 為獨立引擎原生實作，並非模擬器；執行的是原版 Mod 的適配版本，而非光碟原始程式碼。",
           "GT4 Revisited の Spec II はエミュレータではなく独自のネイティブ実装です。ディスク上の元コードではなく、オリジナルModの適合版を動作させています。"),
        tr("If you encounter a bug while playing Spec II in GT4 Revisited, please report it to matt-pulsipher/GT4-Revisited on GitHub. Please do not send these reports to TheAdmiester or the Spec II maintainers.",
           "如在 GT4 Revisited 中游玩 Spec II 遇到问题，请前往 GitHub 的 matt-pulsipher/GT4-Revisited 仓库反馈，请勿向 TheAdmiester 或 Spec II 原维护团队提交。",
           "如在 GT4 Revisited 中遊玩 Spec II 遇到問題，請前往 GitHub 的 matt-pulsipher/GT4-Revisited 倉庫回報，請勿向 TheAdmiester 或 Spec II 原維護團隊提交。",
           "GT4 Revisited で Spec II をプレイ中に不具合を見つけた場合は、GitHub の matt-pulsipher/GT4-Revisited へ報告してください。TheAdmiester 氏や Spec II 開発チームへは送らないでください。"),
        tr("Your Spec II saves, replays and photos are kept separate from your other GT4 games.",
           "你的 Spec II 存档、回放与照片将与其他 GT4 版本分开保存，互不干扰。",
           "你的 Spec II 存檔、重播與相片將與其他 GT4 版本分開儲存，互不干擾。",
           "Spec II のセーブデータ、リプレイ、フォトは他の GT4 データとは別フォルダに保存されます。"),
    };
}

class SpecIINotice : public Screen {
public:
    bool landscape_ui() const override { return true; }
    bool menu_input_any_device() const override { return true; }

    void update(App& app, double dt) override {
        if (!shown_) return; // The input that selected the disc must not also agree.
        bool agree = app.menu().pressed(PadButton::Cross);
        scroll_.tick(dt);
        if (int d = app.menu().vertical()) scroll_.jump(scroll_.offset() + 28 * float(d));
        for (const auto& a : app.pointer()) {
            if (scroll_.input(a)) continue;
            if (a.kind == gt3r::MenuAction::Kind::Click && button_.contains(a.x, a.y)) agree = true;
        }
        if (!agree) return;
        app.config().set("game", "spec_ii_notice", kAgreed);
        app.save_config();
        app.pop();
    }

    void render(App&, Ui& ui) override {
        using namespace gt3r;
        menu_header(ui, "Gran Turismo 4 Spec II", "");
        UiRect body = menu_body(ui);
        body = inset(body, std::max(10.0f, (body.w - 760) / 2));
        button_ = {body.right() - 150, body.bottom() - 48, 150, 48};
        body.h -= 48;
        const float pitch = 19;
        std::vector<std::string> lines;
        for (const char* paragraph : spec_ii_notice_paragraphs()) {
            const auto text = Ui::wrap(paragraph, (body.w - 32) * Ui::kBodyEm / 16);
            lines.insert(lines.end(), text.begin(), text.end());
            lines.emplace_back();
        }
        scroll_.layout(body, 20 + (float(lines.size()) - 1) * pitch, pitch);
        {
            MenuClip clip(ui, body);
            float y = body.y + 10 - scroll_.offset();
            for (const auto& line : lines) {
                ui.label({body.x + 12, y, body.w - 32, pitch}, line, 16, ui.palette().ink);
                y += pitch;
            }
            scroll_.draw(ui);
        }
        menu_button(ui, button_, tr("I agree", "我同意", "我同意", "同意する"), true);
        ui.footer(scroll_.limit() > 0
                      ? tr("{Up/Down} Scroll   {Cross} I agree", "{Up/Down} 滚动   {Cross} 我同意", "{Up/Down} 捲動   {Cross} 我同意", "{Up/Down} スクロール   {Cross} 同意する")
                      : tr("{Cross} I agree", "{Cross} 我同意", "{Cross} 我同意", "{Cross} 同意する"));
        shown_ = true;
    }

private:
    bool shown_ = false;
    gt3r::UiRect button_{};
    gt3r::MenuScroll scroll_;
};

} // namespace

// Over the first screen of Spec II, once (scripted runs: GT4R_DISC_NOTICE=1 alone).
void App::show_disc_notice() {
    const char* asked = SDL_getenv("GT4R_DISC_NOTICE");
    if (scripted_ && !(asked && *asked == '1')) return;
    if (!disc_ || disc_->info().mod != DiscMod::SpecII) return;
    // Earlier builds recorded "seen" for an informational page without this acknowledgment.
    if (config_.get("game", "spec_ii_notice") != kAgreed) push(std::make_unique<SpecIINotice>());
}

} // namespace gt4r
