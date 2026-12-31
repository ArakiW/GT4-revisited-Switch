#include "gt4r/app/sound_editor.h"

#include "gt4r/app/app.h"
#include "gt4r/app/ui_lang.h"
#include "gt4r/audio/car_sound.h"
#include "base/file.h"
#include "base/config.h"
#include "platform/user_files.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace gt4r {
namespace {
constexpr SDL_DialogFileFilter kAudio[] = {{"Recordings", "wav;wave;flac;ogg;oga;mp3"}};
constexpr SDL_DialogFileFilter kBank[] = {{"GT4 sound bank", "engn"}};
std::vector<std::string> target_labels() {
    return {
        tr("Engine", "引擎声浪", "引擎聲浪", "エンジン"),
        tr("Exhaust", "原厂排气", "原廠排氣", "純正マフラー"),
        tr("Sports exhaust", "运动排气", "運動排氣", "スポーツマフラー"),
        tr("Semi-racing exhaust", "半赛用排气", "半賽用排氣", "セミレーシングマフラー"),
        tr("Racing exhaust", "赛用排气", "賽用排氣", "レーシングマフラー"),
    };
}
constexpr const char* kKeys[] = {"engine", "exhaust", "exhaust_1", "exhaust_2", "exhaust_3"};
std::string revs(float v) { return std::to_string(int(v)) + " RPM"; }
} // namespace

void SoundEditor::stop() {
    player_.stop(mixer_);
    player_.set_bank(nullptr);
    preview_.reset();
    sweeping_ = false;
}

void SoundEditor::report(std::string message, bool bad) {
    message_ = std::move(message);
    bad_ = bad;
}

void SoundEditor::play(bool sweep) {
    stop();
    try {
        const auto data = audio::make_sound_bank(layers_);
        preview_ = std::make_shared<gt3r::sound::EngineBank>(audio::parse_engine_bank(data));
        player_.set_bank(preview_);
        player_.input().left = player_.input().right = 0x2000;
        player_.input().dry = true;
        sweeping_ = sweep;
        time_ = 0;
        report("");
    } catch (const std::exception& e) {
        report(e.what(), true);
    }
}

void SoundEditor::update(double seconds) {
    std::string path, error;
    try {
        if (picker_.take(path, error)) {
            if (!error.empty()) report(error, true);
            else if (!path.empty() && action_ == Action::Save) {
                if (!gt3r::platform::is_mobile() && !gt3r::to_lower(path).ends_with(".engn")) {
                    path += ".engn";
                    // The save dialog has not confirmed an overwrite of this new name.
                    if (gt3r::host_path_exists(path))
                        return report(tr("File exists. Choose the .engn file to replace it.", "文件已存在，请直接选择对应 .engn 文件覆盖。", "檔案已存在，請直接選擇對應 .engn 檔案覆寫。", "ファイルが存在します。.engn を選択して上書きしてください。"), true);
                }
                const auto data = audio::make_sound_bank(layers_);
                if (gt3r::write_host_file(path, data)) {
                    saved_name_ = gt3r::platform::picked_file_name(path);
                    report(std::string(tr("Saved ", "已保存 ", "已儲存 ", "保存しました: ")) + saved_name_ + " (" + std::to_string(data.size()) + tr(" bytes)", " 字节)", " 位元組)", " バイト)"));
                } else report(tr("Could not write the sound bank.", "无法写入声浪音色库文件。", "無法寫入聲浪音色庫檔案。", "サウンドバンクを書き込めませんでした。"), true);
            } else if (!path.empty()) {
                const auto name = gt3r::platform::picked_file_name(path);
                importing_ = std::async(std::launch::async, [path, name, folder = action_ == Action::Folder, fade = fade_] {
                    if (folder) return audio::record_folder(path, fade);
                    const int rpm = audio::recording_rpm(name);
                    std::vector<audio::SoundLayer> one;
                    one.push_back(audio::record_layer(path, rpm ? rpm : 1000, fade));
                    one.back().name = name;
                    return one;
                });
            }
        }
        if (importing_.valid() && importing_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            auto added = importing_.get();
            if (added.size() + layers_.size() > 64) throw FormatError("A bank takes at most 64 layers");
            const auto bytes = [](const auto& layers) {
                size_t n = 0;
                for (const auto& l : layers) n += 16 + l.adpcm.size();
                return n;
            };
            if (48 + bytes(layers_) + bytes(added) > audio::kBankBytes) throw FormatError("Bank exceeds 16 MiB");
            selected_ = layers_.size();
            for (auto& layer : added) layers_.push_back(std::move(layer));
            rpm_ = layers_[selected_].rpm;
            report("");
        }
    } catch (const std::exception& e) {
        report(e.what(), true);
    }
    if (!player_.loaded()) return;
    if (sweeping_) {
        time_ += seconds;
        const auto& layers = player_.bank()->layers;
        const double low = layers.front().base_rpm, high = layers.back().base_rpm;
        const double phase = std::abs(std::fmod(time_, 12.0) - 6.0) / 6;
        rpm_ = int(std::lround(high + (low - high) * phase));
    }
    player_.input().rpm = rpm_;
    player_.step(&mixer_);
}

void SoundEditor::build(App& app, PageRows& rows, PageQuestion& question) {
    const bool ready = !busy();
    rows.action(tr("Add recording", "导入音频采样", "匯入音訊取樣", "録音を追加"),
                tr("WAV, FLAC, Ogg Vorbis or MP3", "支持 WAV / FLAC / OGG / MP3", "支援 WAV / FLAC / OGG / MP3", "WAV / FLAC / Ogg / MP3"),
                tr("choose file", "选择文件", "選擇檔案", "選択"), [this, &app] {
        stop();
        action_ = Action::File;
        picker_.open_file(app, kAudio, 1);
    }).enabled = ready;
    if (!gt3r::platform::is_mobile())
        rows.action(tr("Add folder", "批量导入文件夹", "批次匯入資料夾", "フォルダを追加"),
                    tr("One recording per RPM", "按转速批量导入多段音频", "依轉速批次匯入多段音訊", "回転数ごとの録音を一括読込"),
                    tr("choose folder", "选择目录", "選擇目錄", "選択"), [this, &app] {
            stop();
            action_ = Action::Folder;
            picker_.open_folder(app);
        }).enabled = ready;
    rows.slider(tr("Loop fade on import", "导入循环淡入淡出", "匯入循環淡入淡出", "ループフェード"), float(fade_), 0, 200, 5, [](float f) { return std::to_string(int(f)) + " ms"; },
                [this](float f) { fade_ = int(f); });
    if (importing_.valid()) rows.info(tr("Encoding", "正在编码", "正在編碼", "変換中"), tr("Converting recordings to PS-ADPCM", "正在转换为游戏声浪格式...", "正在轉換為遊戲聲浪格式...", "PS-ADPCMに変換中..."));
    if (layers_.empty()) {
        rows.heading(tr("Recording tips", "采样制作提示", "取樣製作提示", "録音のヒント"));
        rows.info(tr("Hold a steady speed", "保持稳定转速录音", "保持穩定轉速錄音", "一定回転数で録音"),
                  tr("Up to 20 seconds and 8 MiB per clip", "单段最长 20 秒、不超过 8 MiB", "單段最長 20 秒、不超過 8 MiB", "1クリップ最大20秒・8 MiBまで"));
        rows.info(tr("End each name with its RPM", "文件名末尾标注转速", "檔名結尾標註轉速", "ファイル名末尾にRPMを記載"), "engine_900.wav, engine_3000.wav");
        return;
    }
    rows.heading(tr("Preview", "实时试听", "即時試聽", "プレビュー"));
    std::string active;
    if (preview_) {
        for (const auto& slot : player_.slots()) {
            if (slot.layer < 0 || !slot.sounding) continue;
            if (!active.empty()) active += " + ";
            active += revs(preview_->layers[size_t(slot.layer)].base_rpm);
        }
    }
    rows.action(player_.loaded() ? tr("Stop", "停止试听", "停止試聽", "停止") : tr("Play", "开始试听", "開始試聽", "再生"),
                active.empty() ? tr("Listen at the selected RPM", "按当前设定转速试听声浪", "依目前設定轉速試聽聲浪", "指定RPMで試聴") : active,
                player_.loaded() ? tr("stop", "停止", "停止", "停止") : tr("play", "播放", "播放", "再生"), [this] {
        if (player_.loaded()) stop();
        else play(false);
    }).enabled = ready;
    rows.action(tr("Sweep through layers", "全转速段拉转试听", "全轉速段拉轉試聽", "全回転域スイープ"),
                sweeping_ ? tr("Playing", "正在拉转播放", "正在拉轉播放", "再生中") : tr("Idle to redline and back", "从怠速拉升至红线再回落", "從怠速拉升至紅線再回落", "アイドリングからレッドラインまで"),
                tr("sweep", "拉转", "拉轉", "スイープ"),
                [this] { play(true); }).enabled = ready && layers_.size() > 1;
    int top = 10000;
    for (const auto& layer : layers_) top = std::max(top, layer.rpm);
    rows.slider(tr("Preview RPM", "试听转速", "試聽轉速", "プレビュー回転数"), float(rpm_), 200, float(std::max(top, rpm_)), 50, revs,
                [this](float v) { sweeping_ = false; rpm_ = int(v); });

    rows.heading(std::string(tr("Layers (", "声浪分层 (", "聲浪分層 (", "レイヤー (")) + std::to_string(layers_.size()) + tr(" of 64)", " / 64)", " / 64)", " / 64)"));
    std::vector<std::string> names;
    for (const auto& l : layers_) names.push_back(l.name);
    rows.choice(tr("Recording", "当前采样层", "目前取樣層", "録音レイヤー"), names, selected_, [this](size_t i) {
        selected_ = i;
        sweeping_ = false;
        rpm_ = layers_[i].rpm;
    });
    const auto& layer = layers_[selected_];
    rows.slider(tr("Recorded RPM", "采样基准转速", "取樣基準轉速", "録音基準RPM"), float(layer.rpm), 200, 32000, 25, revs, [this](float v) {
        const bool playing = player_.loaded();
        layers_[selected_].rpm = rpm_ = int(v);
        report("");
        if (playing) play(false);
    });
    rows.slider(tr("Layer volume", "分层音量", "分層音量", "レイヤー音量"), float(layer.volume) * 100 / 16383, 0, 100, 1,
                [](float v) { return std::to_string(int(std::lround(v))) + "%"; }, [this](float v) {
        auto& current = layers_[selected_];
        current.volume = int(std::lround(v * 16383 / 100));
        // Only the layer player reads this table. The mixer keeps the shared
        // sample data, so live gain adjustments never restart a loop.
        if (preview_)
            for (auto& sample : preview_->layers)
                if (sample.base_rpm == current.rpm) sample.volume = s16(current.volume);
        report("");
    });
    rows.action(tr("Remove recording", "移除当前采样", "移除目前取樣", "録音を削除"), layer.name, tr("remove", "移除", "移除", "削除"), [this] {
        stop();
        layers_.erase(layers_.begin() + selected_);
        if (selected_) --selected_;
        if (!layers_.empty()) rpm_ = layers_[selected_].rpm;
        report("");
    }).enabled = ready;
    rows.heading(tr("Export", "导出音色库", "匯出音色庫", "エクスポート"));
    rows.choice(tr("Sound", "目标声道", "目標聲道", "サウンド種別"), target_labels(), target_, [this](size_t i) { target_ = i; saved_name_.clear(); });
    const std::string key = kKeys[target_];
    rows.action(tr("Save GT4 bank", "保存 GT4 声浪库", "儲存 GT4 聲浪庫", "GT4バンク保存"), key + ".engn", tr("save", "保存", "儲存", "保存"), [this, &app, key] {
        stop();
        try {
            audio::make_sound_bank(layers_);
            action_ = Action::Save;
            picker_.save_file(app, kBank, 1, key + ".engn");
        } catch (const std::exception& e) {
            report(e.what(), true);
        }
    }).enabled = ready;
    rows.info(tr("Car file   [sounds]", "车辆配置 [sounds]", "車輛設定 [sounds]", "車種定義 [sounds]"), key + " = sounds/" + (saved_name_.empty() ? key + ".engn" : saved_name_));
    rows.action(tr("New bank", "新建空白音色库", "新建空白音色庫", "新規バンク"),
                tr("Clear the editor", "清空当前编辑器内容", "清空目前編輯器內容", "エディタをクリア"),
                tr("clear", "清空", "清空", "クリア"), [this, &question] {
        question.ask(tr("Start a new bank?", "确认新建空白音色库？", "確認新建空白音色庫？", "新しいバンクを作成しますか？"),
                     {tr("Unsaved changes will be lost. Your recordings and saved banks will stay on disk.", "未保存的修改将会丢失，已导入的原始音频和保存过的文件不受影响。", "未儲存的修改將會遺失，已匯入的原始音訊和儲存過的檔案不受影響。", "未保存の変更は失われます。録音ファイルと保存済みバンクは残ります。")},
                     tr("Clear", "清空", "清空", "クリア"), tr("Cancel", "取消", "取消", "キャンセル"), [this] {
            stop();
            layers_.clear();
            saved_name_.clear();
            selected_ = 0;
            report("");
        });
    }).enabled = ready;
}

} // namespace gt4r
