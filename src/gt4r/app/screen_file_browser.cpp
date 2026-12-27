// The game's own file browser (the engine's platform/file_window.h): the folders and files on this computer, on a page of the
// game, for a file to open, a folder, or a place to save a file. A VR headset shows only the game's pages, so there it takes the
// place of the system's file window; elsewhere it opens when the system's file window cannot.

#include "gt4r/app/app.h"
#include "gt4r/app/page.h"
#include "gt4r/app/ui_lang.h"

#include "base/file.h"
#include "platform/file_window.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace gt4r {

namespace {

using Request = gt3r::platform::FileWindowRequest;

class FileBrowserScreen : public Screen {
public:
    FileBrowserScreen(Request request, gt3r::platform::FileWindowAnswer answer) : request_(std::move(request)), answer_(std::move(answer)) {
        go(gt3r::platform::browse_start_folder(request_.browse_start.empty() ? request_.start : request_.browse_start));
    }
    ~FileBrowserScreen() override { finish(""); } // (closed with the pages under it: cancelled)

    bool menu_input_any_device() const override { return true; }

    bool landscape_ui() const override { return true; }
    void update(App& app, double) override {
        build(app);
        if (app.menu().pressed(PadButton::Circle) || app.menu().pressed(PadButton::Triangle)) {
            close(app, "");
            return;
        }
        rows_.update(app);
        if (!next_.empty()) go(std::exchange(next_, {}));
        build(app);
    }

    void render(App& app, Ui& ui) override {
        page_header(app, ui, title(), dir_, tr("Cancel", "取消", "取消", "キャンセル"));
        rows_.render(ui, gt3r::menu_body(ui));
        ui.footer(tr("{Up/Down} Select   {Cross} Choose   {Triangle} Cancel",
                     "{Up/Down} 选择   {Cross} 确认   {Triangle} 取消",
                     "{Up/Down} 選擇   {Cross} 確認   {Triangle} 取消",
                     "{Up/Down} 選択   {Cross} 決定   {Triangle} キャンセル"));
    }

private:
    std::string title() const {
        if (!request_.title.empty()) return request_.title;
        return request_.kind == Request::Kind::OpenFolder ? tr("Choose a folder", "选择文件夹", "選擇資料夾", "フォルダを選択")
             : request_.kind == Request::Kind::SaveFile   ? tr("Save a file", "保存文件", "儲存檔案", "ファイルを保存")
                                                          : tr("Choose a file", "选择文件", "選擇檔案", "ファイルを選択");
    }

    void finish(const std::string& path) {
        if (!answer_) return;
        auto answer = std::move(answer_);
        answer_ = nullptr;
        answer(path, "");
    }

    void close(App& app, const std::string& path) {
        app.pop();
        finish(path);
    }

    void go(std::string dir) {
        dir_ = std::move(dir);
        folders_.clear(), files_.clear();
        for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(dir_)) {
            if (e.name.empty() || e.name[0] == '.') continue;
            if (e.dir) folders_.push_back(e);
            else if (request_.kind != Request::Kind::OpenFolder && gt3r::platform::browse_matches(e.name, request_.extensions)) files_.push_back(e);
        }
        places_ = gt3r::platform::browse_places();
        rows_.selected = -1;
        rows_.scroll = {};
    }

    void build(App& app) {
        namespace fw = gt3r::platform;
        App* a = &app;
        rows_.rows.clear();
        if (request_.kind == Request::Kind::OpenFolder) rows_.action(tr("Choose this folder", "选择当前文件夹", "選擇目前資料夾", "このフォルダを選択"), "", "", [this, a] { close(*a, dir_); });
        if (request_.kind == Request::Kind::SaveFile) {
            const std::string path = fw::browse_child(dir_, request_.name, false);
            rows_.action(std::string(gt3r::host_path_exists(path) ? tr("Replace ", "覆盖保存：", "覆蓋儲存：", "上書き保存：") : tr("Save here as ", "保存至此：", "儲存至此：", "ここに保存：")) + request_.name, "", "", [this, a, path] { close(*a, path); });
        }
        if (!files_.empty()) {
            rows_.heading(request_.kind == Request::Kind::SaveFile ? tr("Replace a file", "覆盖已有文件", "覆蓋已有檔案", "既存ファイルを上書き") : tr("Files here", "当前目录文件", "目前目錄檔案", "ファイル一覧"));
            for (const gt3r::HostDirEntry& e : files_) {
                const std::string path = fw::browse_child(dir_, e.name, false);
                rows_.action(e.name, fw::browse_size_text(e.size), "", [this, a, path] { close(*a, path); });
            }
        }
        rows_.heading(tr("Folders", "文件夹", "資料夾", "フォルダ"));
        if (std::string up = fw::browse_parent(dir_); !up.empty()) rows_.action(tr("Up one folder", "返回上一级", "返回上一層", "上のフォルダへ"), "..", "", [this, up] { next_ = up; });
        for (const gt3r::HostDirEntry& e : folders_) {
            const std::string dir = fw::browse_child(dir_, e.name, true);
            rows_.action(e.name, "", "", [this, dir] { next_ = dir; });
        }
        rows_.heading(tr("Places", "常用位置", "常用位置", "場所"));
        for (const fw::BrowsePlace& p : places_) {
            const std::string dir = p.dir;
            rows_.action(p.name, p.dir, "", [this, dir] { next_ = dir; });
        }
    }

    Request request_;
    gt3r::platform::FileWindowAnswer answer_;
    PageRows rows_;
    std::string dir_, next_;
    std::vector<gt3r::HostDirEntry> folders_, files_;
    std::vector<gt3r::platform::BrowsePlace> places_;
};

} // namespace

std::unique_ptr<Screen> make_file_browser_screen(gt3r::platform::FileWindowRequest request, gt3r::platform::FileWindowAnswer answer) {
    return std::make_unique<FileBrowserScreen>(std::move(request), std::move(answer));
}

} // namespace gt4r
