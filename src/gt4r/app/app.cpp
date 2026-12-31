#include "gt4r/app/app.h"

#include "app/achievements_ui.h"
#include "gt4r/race/gt4_achievements.h"
#include "gt4r/app/screen_campaign_creator.h"
#include "gt4r/app/app_identity.h"
#include "gt4r/app/boot_splash.h"
#include "gt4r/app/disc_letters.h"
#include "gt4r/app/launcher.h"
#include "gt4r/app/paths.h"
#include "gt4r/app/online.h"
#include "gt4r/app/presence.h"
#include "gt4r/app/updates.h"

#include "gt4r/formats/course/course_recipe.h"
#include "gt4r/input/player_controls.h"
#include "gt4r/menu/game.h"
#include "gt4r/save/host_files.h"
#include "gt4r/menu/program_tables.h"
#include "gt4r/platform/memory.h"
#include "gt4r/platform/switch_gpu_opt.h"
#include "gt4r/race/car_liveries.h"

#include "app/button_prompts.h"
#include "app/online_lobby.h"
#include "net/join_link.h"
#include "base/engine_handoff.h"
#include "base/hitch.h"
#include "base/file.h"
#include "base/flight_recorder.h"
#include "base/log.h"
#include "base/log_file.h"
#include "base/profiler.h"
#include "base/screen_stack.h"
#include "formats/png_writer.h"
#include "formats/texture_pack.h"
#include "game/gt_save.h"
#include "platform/crash_handlers.h"
#include "platform/file_window.h"
#include "platform/ios_files.h"
#include "platform/mac_layer.h"
#include "platform/render_scale.h"
#include "render/gpu_gles.h"
#include "vfs/mod_archive.h"
#include "gt4r/app/shot_frames.h"
#include "gt3r_version.h"
#include "gt4r_version.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>

#if defined(__APPLE__)
#include <dlfcn.h>
#endif

#if defined(SDL_PLATFORM_SWITCH)
// libnx's headers declare C functions without an extern "C" of their own: <switch.h> is
// the one that opens the block they belong in.
#include <switch.h>
#endif

namespace gt4r {

namespace icon_data { // (generated from packaging/icon.png: CMakeLists.txt)
extern const unsigned char kAppIconPng[];
extern const std::size_t kAppIconPng_size;
} // namespace icon_data

namespace {

// The window's (and on macOS the Dock's) icon, from the packages' own picture reduced to 256 px. Packaged builds have a bundle
// icon already; a bare development binary has none.
void set_window_icon(SDL_Window* window) {
#if !defined(__ANDROID__)
    SDL_IOStream* io = SDL_IOFromConstMem(icon_data::kAppIconPng, icon_data::kAppIconPng_size);
    SDL_Surface* full = io ? SDL_LoadPNG_IO(io, true) : nullptr;
    if (!full) {
        LOG_WARN("The application icon could not be read: %s", SDL_GetError());
        return;
    }
    SDL_Surface* small = SDL_ScaleSurface(full, 256, 256, SDL_SCALEMODE_LINEAR);
    SDL_SetWindowIcon(window, small ? small : full);
    if (small) SDL_DestroySurface(small);
    SDL_DestroySurface(full);
#else
    (void)window;
#endif
}

#if !defined(SDL_PLATFORM_ANDROID)
const SDL_DialogFileFilter kDiscFilters[] = {
    {"PS2 disc images", "iso;chd"},
    {"All files", "*"},
};
#endif

// A scripted run keeps its pace when its window is hidden or covered: on macOS the system
// otherwise stretches a background app's sleeps (App Nap), by seconds at a time, and the run's
// frames fall out of step with what goes by the clock. The process says it is doing work the
// user asked for (NSProcessInfo beginActivityWithOptions:reason:), through the Objective-C
// runtime the system's frameworks already loaded.
void keep_pace_in_background() {
#if defined(__APPLE__)
    using Id = void*;
    using GetClass = Id (*)(const char*);
    using RegisterName = Id (*)(const char*);
    const auto get_class = reinterpret_cast<GetClass>(dlsym(RTLD_DEFAULT, "objc_getClass"));
    const auto sel = reinterpret_cast<RegisterName>(dlsym(RTLD_DEFAULT, "sel_registerName"));
    void* send = dlsym(RTLD_DEFAULT, "objc_msgSend");
    if (!get_class || !sel || !send) return;
    const Id info = reinterpret_cast<Id (*)(Id, Id)>(send)(get_class("NSProcessInfo"), sel("processInfo"));
    const Id reason = reinterpret_cast<Id (*)(Id, Id, const char*)>(send)(get_class("NSString"), sel("stringWithUTF8String:"), "a scripted run");
    if (!info || !reason) return;
    // NSActivityUserInitiatedAllowingIdleSystemSleep | NSActivityLatencyCritical
    const unsigned long long options = (0x00FFFFFFull & ~(1ull << 20)) | 0xFF00000000ull;
    const Id activity = reinterpret_cast<Id (*)(Id, Id, unsigned long long, Id)>(send)(info, sel("beginActivityWithOptions:reason:"), options, reason);
    if (activity) reinterpret_cast<Id (*)(Id, Id)>(send)(activity, sel("retain")); // held for the process's life
#endif
}

// With a window claimed, SDL's Vulkan backend frees the memory of released buffers and textures only in a submit that asked for
// the window's picture. A windowless run presents nothing, so its transfer buffers' memory grew until the device was lost. An
// empty command buffer asks instead: a hidden window has no picture to give, and nothing waits for the display. (The other
// backends free theirs in any submit, and might wait for the display here.)
void free_unpresented_memory(const gt3r::render::GpuContext& gpu) {
    const char* driver = gpu.gles() ? nullptr : gpu.driver_name();
    if (!driver || std::strcmp(driver, "vulkan") != 0) return;
    SDL_Window* window = SDL_GetRenderWindow(gpu.renderer2d()); // (none with a headset: nothing claimed by the renderer)
    if (!window || !(SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN)) return;
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu.device());
    if (!cmd) return;
    SDL_GPUTexture* none = nullptr;
    SDL_AcquireGPUSwapchainTexture(cmd, window, &none, nullptr, nullptr);
    SDL_SubmitGPUCommandBuffer(cmd);
}

} // namespace

double App::resident_mb() { return double(gt3r::memory::resident_bytes()) / (1024.0 * 1024.0); }

bool started_by_launcher() { return launcher_flag(SDL_getenv("RECOMPLAUNCHER")); }

std::string user_data_dir() {
    std::string dir = named_data_dir(SDL_getenv("GT4R_DATA_DIR"), SDL_getenv("RECOMPLAUNCHER_DATA"));
    if (!dir.empty()) {
#if defined(_WIN32)
        if (dir.back() != '/' && dir.back() != '\\') dir += '\\'; // (the system's own separator, as SDL_GetPrefPath ends)
#else
        if (dir.back() != '/' && dir.back() != '\\') dir += '/';
#endif
        return dir;
    }
#if defined(SDL_PLATFORM_IOS)
    // iOS: the app's Documents, which the Files app and Finder show as GT4 Revisited (Info-iOS.plist's UIFileSharingEnabled):
    // the disc image and mods go in, pictures, replays and saves come out. SDL_GetPrefPath's Library folder is hidden from both.
    if (const char* docs = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS)) return docs;
#endif
    const std::string base = SDL_GetBasePath() ? SDL_GetBasePath() : "";
    if (const std::string beside = gt3r::game::app_bundle_folder(base); !beside.empty() && gt3r::host_path_exists(beside + "portable.ini")) {
        dir = beside;
    } else if (!base.empty() && gt3r::host_path_exists(base + "portable.ini")) {
        dir = base;
    } else if (char* pref = SDL_GetPrefPath("GT4Revisited", "GT4Revisited")) {
        dir = pref;
        SDL_free(pref);
    }
#if defined(SDL_PLATFORM_SWITCH)
    // Switch: the SD card, in the folder the NRO lives in. SDL's own preference path is
    // just the working directory there, which is not dependable (nxlink runs the NRO from
    // elsewhere), so the folder is fixed and depends on neither.
    dir = "sdmc:/switch/gt4r/";
#endif
    return dir;
}

#if defined(SDL_PLATFORM_SWITCH)
namespace {

constexpr u64 kSwitchDlc1Id = 0x0100673400049001ULL; // DataPack DLC1 (pool.02, pool.03)
constexpr u64 kSwitchDlc2Id = 0x0100673400049002ULL; // Optional HD Track Textures DLC2 (mods/)
constexpr u64 kSwitchDlc3Id = 0x0100673400049003ULL; // Optional Tourist Trophy Disc DLC3 (discs/, mods/)
constexpr u64 kSwitchDlc4Id = 0x0100673400049004ULL; // Optional GT3 A-Spec Disc DLC4 (discs/, mods/)

bool mount_switch_dlc(u64 dlc_id, const char* mount_name) {
    // Concrete storage IDs valid across real Horizon OS (Switch SD/NAND), Ryujinx, and Citron.
    // NEVER pass None(0)/Any(6) (Ryujinx KeyNotFoundException) or GameCard(2) (Citron assertion).
    const NcmStorageId storages[] = {
        NcmStorageId_SdCard,
        NcmStorageId_BuiltInUser,
    };
    Result last_rc = 0;
    for (NcmStorageId st : storages) {
        Result rc = romfsMountFromDataArchive(dlc_id, st, mount_name);
        if (R_SUCCEEDED(rc)) {
            LOG_INFO("Mounted Switch DLC %016llx as %s:/ (storage=%d)",
                     static_cast<unsigned long long>(dlc_id), mount_name, static_cast<int>(st));
            return true;
        }
        last_rc = rc;
    }
    LOG_INFO("Switch DLC %016llx (%s:/) not mounted (last data rc=0x%x)",
             static_cast<unsigned long long>(dlc_id), mount_name, static_cast<unsigned>(last_rc));
    return false;
}

} // namespace
#endif

bool App::missing_switch_dlc1() const {
#if defined(SDL_PLATFORM_SWITCH)
    return gt3r::host_path_exists("romfs:/discs/pool.00") &&
           !gt3r::host_path_exists("romfs:/discs/pool.02") &&
           (!switch_dlc1_mounted_ || !gt3r::host_path_exists("dlc1:/discs/pool.02"));
#else
    return false;
#endif
}

bool App::init(int argc, char** argv) {
#if defined(SDL_PLATFORM_SWITCH)
    if (!gt3r::unified_switch_platform_active()) {
        // The Switch's filesystems, mounted before anything reads or writes a file: the SD
        // card (sdmc:/, where the game, the disc image and the saves live) and the NRO's own
        // romfs. libnx mounts them into newlib's device table, so the ordinary stdio calls
        // work on them afterwards.
        if (fsdevMountSdmc() != 0) LOG_WARN("The SD card could not be mounted");
        romfsInit();
        // The console's network sockets, for the engine's own net code.
        if (socketInitializeDefault() != 0) LOG_WARN("The network sockets could not be initialized");
    }
    // The engine's own data folder (game::user_data_dir, in the shared engine) reads
    // GT3R_DATA_DIR first, so the whole game - saves, logs, args.txt - keeps to the one
    // folder on the SD card.
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "GT3R_DATA_DIR", "sdmc:/switch/gt4r/", true);
    setenv("GT3R_DATA_DIR", "sdmc:/switch/gt4r/", 1); // (for what reads the process environment)
    // The console's own stick sign (the port takes the raw Y as up-positive, but nothing on
    // a machine without a console can prove it, so the player can say which way theirs
    // goes: config.ini's [switch] invert_y = 1). It has to be known before SDL starts:
    // SDL builds the pads' mapping when the joystick subsystem starts, and the mapping
    // fixes the sign for good (the card's args.txt can say the same with
    // --env GT4R_SWITCH_INVERT_Y=1, which is read before SDL starts as well).
    {
        if (const auto cfg = gt3r::IniDocument::load("sdmc:/switch/gt4r/config.ini"))
            if (const auto v = cfg->get("switch", "invert_y"); v && *v != "0") {
                SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "GT4R_SWITCH_INVERT_Y", "1", true);
                setenv("GT4R_SWITCH_INVERT_Y", "1", 1); // (what reads std::getenv, as the --env option does)
            }
    }
#endif
    SDL_SetAppMetadata(kAppName, GT4R_VERSION, kAppId);
    name_the_engine();
    install_builtin_kanji_fallback();
    // The device test's copy keeps a log of its own (gt4r-device-test.log; the game's stays as it is).
    bool device_test = false;
    for (int i = 1; i < argc; ++i) device_test = device_test || std::string_view(argv[i]) == "--device-test";
    if (device_test) gt3r::set_app_identity({kAppName, GT4R_VERSION, "gt4r-device-test"});
    // The log file first, so that it has everything after it: gt4r.log in the data folder (app_identity.h), the session before
    // in gt4r.prev.log, and why the game closed when it did not close by itself.
    {
        const std::string dir = user_data_dir();
#if defined(SDL_PLATFORM_SWITCH)
        SDL_CreateDirectory("sdmc:/switch");
#endif
        SDL_CreateDirectory(dir.c_str());
        gt3r::log_file::open(dir);
    }
#if defined(SDL_PLATFORM_SWITCH)
    if (gt3r::unified_switch_platform_active()) {
        switch_dlc1_mounted_ = gt3r::switch_dlc_mounted(1);
        switch_dlc2_mounted_ = gt3r::switch_dlc_mounted(2);
        LOG_INFO("Switch DLC mounts active: dlc1=%d dlc2=%d dlc3=%d dlc4=%d",
                 int(gt3r::switch_dlc_mounted(1)), int(gt3r::switch_dlc_mounted(2)),
                 int(gt3r::switch_dlc_mounted(3)), int(gt3r::switch_dlc_mounted(4)));
    } else {
        if (R_SUCCEEDED(apmInitialize())) {
            switch_apm_inited_ = true;
            // Official retail-safe handheld high-GPU profile (0x92220007: 1020 MHz CPU, 460.8 MHz GPU in handheld).
            const Result rc = apmSetPerformanceConfiguration(ApmPerformanceMode_Normal, 0x92220007u);
            if (R_SUCCEEDED(rc)) LOG_INFO("Switch: APM handheld performance configuration set (0x92220007, 460.8 MHz GPU)");
            else LOG_WARN("Switch: apmSetPerformanceConfiguration(0x92220007) failed (0x%x)", rc);
        }
        switch_dlc1_mounted_ = mount_switch_dlc(kSwitchDlc1Id, "dlc1");
        switch_dlc2_mounted_ = mount_switch_dlc(kSwitchDlc2Id, "dlc2");
    }
#endif
    gt3r::flight_recorder::record("app", "init %s", GT4R_VERSION);
    if (const char* c = SDL_getenv("GT4R_CRASH_TEST")) gt3r::platform::crash_test(c); // throw | segv | abort
    const bool mobile = gt3r::platform::is_mobile();
    // Phones and tablets have no command line: <user data>/args.txt holds one argument a line (for tests), and "--env NAME=value"
    // there sets a variable the run reads.
    std::vector<std::string> arg_list;
    if (argv && argc > 0) {
        arg_list.reserve(size_t(argc));
        for (int i = 0; i < argc; ++i)
            if (argv[i]) arg_list.emplace_back(argv[i]);
    }
    std::vector<char*> arg_ptrs;
#if defined(SDL_PLATFORM_SWITCH)
    // Switch: the console has no command line of its own either; <data>/args.txt holds one
    // argument a line (the disc image, then the options).
    const bool switch_args = true;
#else
    const bool switch_args = false;
#endif
    // The arguments of the file. A console (and a phone) has no command line of its own: the
    // file holds them all - the disc image first, the options after it.
    std::vector<std::string> file_args;
    if ((mobile || switch_args) && !device_test) // (the device test's copy: its own arguments only)
        if (const std::optional<Bytes> extra = gt3r::read_host_file(user_data_dir() + "args.txt")) {
            for (std::string_view line : gt3r::split(std::string_view(reinterpret_cast<const char*>(extra->data()), extra->size()), '\n')) {
                const std::string_view t = gt3r::trim(line);
                if (t.empty()) continue;
                // An option and its value on one line ("--shot sdmc:/shot.png") are two
                // arguments; a value with spaces in it goes on a line of its own.
                if (t.size() > 2 && t[0] == '-' && t[1] == '-') {
                    const size_t space = t.find(' ');
                    if (space != std::string_view::npos) {
                        file_args.emplace_back(t.substr(0, space));
                        file_args.emplace_back(gt3r::trim(t.substr(space + 1)));
                        continue;
                    }
                }
                file_args.emplace_back(t);
            }
            for (size_t i = 0; i < file_args.size(); ++i) {
                if (file_args[i] != "--env") continue;
                if (i + 1 >= file_args.size()) break;
                const std::string& kv = file_args[++i];
                if (const size_t eq = kv.find('='); eq != std::string::npos && eq > 0) {
                    const std::string name = kv.substr(0, eq), value = kv.substr(eq + 1);
                    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), name.c_str(), value.c_str(), true);
#if !defined(_WIN32)
                    setenv(name.c_str(), value.c_str(), 1); // (what reads std::getenv)
#endif
                }
            }
            LOG_INFO("args.txt: %zu arguments", file_args.size());
        }
    // Where the file's arguments begin: on a console the program has no arguments of its
    // own, so the file's first one (the disc image) is the first argument there.
    const size_t file_args_from = arg_list.size();
    arg_list.insert(arg_list.end(), file_args.begin(), file_args.end());
    for (std::string& a : arg_list) arg_ptrs.push_back(a.data());
    argc = int(arg_ptrs.size()), argv = arg_ptrs.data();
    {
        gt3r::Profiler& prof = gt3r::global_profiler();
        prof.bind_current_thread();
        if (const char* e = SDL_getenv("GT4R_PROFILE"); e && *e && std::strcmp(e, "0") != 0) {
            prof.set_enabled(true);
            profile_report_on_exit_ = true;
        }
    }
    device_test = device_test_args(arg_list); // (app/device_test.cpp: its scene in GT4R_RACE, before the run's mode is read)
#ifdef SDL_PLATFORM_WINDOWS
    // Xbox pads through SDL's RAWINPUT driver, for their impulse triggers, unless [input] xbox_driver = xinput: SDL takes it
    // as it starts its joysticks.
    {
        const std::optional<gt3r::IniDocument> cfg = gt3r::IniDocument::load(user_data_dir() + "config.ini");
        SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, gt3r::InputManager::xbox_rawinput(cfg ? *cfg : gt3r::IniDocument{}) ? "1" : "0");
    }
#endif
    run_ = settings::RunMode::of(std::vector<std::string>(argv + std::min(argc, 1), argv + argc), [](const char* name) { return SDL_getenv(name); });
    try {
        if (auto cfg = BenchmarkSession::parse(std::vector<std::string>(argv + std::min(argc, 1), argv + argc)))
            benchmark_ = std::make_unique<BenchmarkSession>(std::move(*cfg));
    } catch (const std::exception& e) {
        LOG_ERROR("Benchmark: %s", e.what());
        return false;
    }
    if (benchmark_ && !benchmark_->config().explicit_pace) run_.pace = 0; // unpaced unless --pace was explicitly passed
    if (mobile) run_.windowless = false, run_.pace = 0; // (a phone's window is its screen, always shown and paced by it)
#if GT3R_XR
    // A headset's controllers' pad reaches the game without the window's focus, which the headset has (the Quest's window is
    // never shown); and text is typed on the game's own keyboard. (A scripted run on a computer keeps its window hidden.)
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
#endif
    if (run_.windowless) {
        // Nothing of the run reaches whoever is at the machine: no Dock icon and no activation, no sound (unless the environment
        // names a driver: what is set there comes first), the display may sleep.
        SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
        SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
        LOG_INFO("No window, no sound, no real input (--visible shows a scripted run)");
    }
    if (device_test) SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy"); // the benchmark's copy is silent (a phone's too)
#ifdef SDL_PLATFORM_ANDROID
    // Logitech wheels' force feedback (G29 in PS3 mode, G27, G25, Driving Force GT): Android plays none for them, so SDL's Logitech
    // driver talks to the wheel over USB itself (the player is asked to allow it; refused, the wheel steers without it).
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_LG4FF, "1");
#endif
    // (a scripted run's controllers are its own: none is opened)
    // (phones and tablets: the accelerometer, for tilt steering)
    // (the stick hook is the exception: it forces the console's own driver, and SDL only updates a pad
    // when the joystick subsystem is up -- without it the forced stick never reaches the game)
    const bool stick_hook = SDL_getenv("GT4R_PAD_AXES") != nullptr;
    const SDL_InitFlags input_flags = ((run_.scripted && !stick_hook) || benchmark_) ? SDL_InitFlags(0) : SDL_INIT_GAMEPAD | SDL_INIT_JOYSTICK | (mobile ? SDL_INIT_SENSOR : SDL_InitFlags(0));
    // (a recorded run opens no sound device: its sound is mixed a frame at a time into the recording, video_recorder.h)
    if (!SDL_Init(SDL_INIT_VIDEO | (run_.recording ? SDL_InitFlags(0) : SDL_INIT_AUDIO) | input_flags)) {
        LOG_ERROR("SDL_Init failed: %s", SDL_GetError());
        return false;
    }
    if (const char* driver = SDL_GetCurrentAudioDriver()) LOG_INFO("Sound: SDL's %s driver", driver); // ("dummy": none)
    scripted_ = run_.scripted;
    // (the device test's copy: Esc and Android's back button stop it)
    if (benchmark_) {
        SDL_SetEventFilter([](void*, SDL_Event* e) { return !settings::is_real_input(e->type); }, nullptr);
        benchmark_->note_input_lock(input_flags == 0, true);
    } else if (device_test)
        SDL_SetEventFilter([](void*, SDL_Event* e) {
            const bool stop = e->type == SDL_EVENT_KEY_DOWN && (e->key.scancode == SDL_SCANCODE_ESCAPE || e->key.scancode == SDL_SCANCODE_AC_BACK);
            if (stop) e->key.scancode = SDL_SCANCODE_AC_BACK;
            return stop || !settings::is_real_input(e->type);
        }, nullptr);
    else if (scripted_) SDL_SetEventFilter([](void*, SDL_Event* e) { return !settings::is_real_input(e->type); }, nullptr);
    data_dir_ = user_data_dir();
    SDL_CreateDirectory(data_dir_.c_str());
    achievements.start(data_dir_, !scripted_ && !run_.windowless && !device_test && !benchmark_);
    SDL_CreateDirectory(mods_dir().c_str());
    gt3r::delete_removed_mods(mods_dir()); // (what a game closed meanwhile left)
    config_path_ = data_dir_ + "config.ini";
    if (auto cfg = gt3r::IniDocument::load(config_path_)) config_ = std::move(*cfg);
    if (const auto lang = config_.get("game", "language"); lang && !lang->empty()) set_ui_lang(parse_ui_lang(*lang));
    else set_ui_lang(detect_system_ui_lang());
    // The console's own stick sign, decided before SDL started (see the platform's block above):
#if defined(SDL_PLATFORM_SWITCH)
    {
        const char* s = SDL_getenv("GT4R_SWITCH_INVERT_Y");
        LOG_INFO("Switch: the console's stick Y sign is %s", (s && *s && SDL_strcmp(s, "0") != 0) ? "turned over (config.ini or args.txt)" : "the upstream port's (up-positive)");
        // The console's own memory: what the game was given, and how much of it is in use.
        const gt4r::platform::MemoryInfo mem = gt4r::platform::memory_info();
        if (mem.known && mem.available)
            LOG_INFO("Switch: the game was given %llu MB of the console's memory, %llu MB of it in use",
                     (unsigned long long)(mem.available / (1024 * 1024)), (unsigned long long)(mem.used / (1024 * 1024)));
    }
#endif
    // iOS: the disc images and folders picked in the Files app's picker are readable again (their bookmarks), and those of the
    // app's own folder from an earlier install are found in this one's (the engine's platform/ios_files.h). Elsewhere nothing.
    {
        bool restored = gt3r::platform::restore_disc_access(config_, data_dir_);
        restored = gt3r::platform::restore_folder_access(config_, "music", "folder", data_dir_) || restored;
        restored = gt3r::platform::restore_folder_access(config_, "saves", "folder", data_dir_) || restored;
        if (restored) save_config();
    }
    LOG_INFO("%s %s (engine %s); user data: %s", kAppName, GT4R_VERSION, GT3R_VERSION, data_dir_.c_str());
    if (benchmark_) {
        const BenchmarkSession::Config& bc = benchmark_->config();
        if (bc.settings_profile == gt3r::benchmark::SettingsProfile::Canonical) {
            gt3r::benchmark::apply_canonical_profile(config_, bc.music_mode);
            config_.set("video", "smoke_picture", "full");
            config_.set("video", "menu_car_stage", "full");
            config_.set("video", "car_reflection_method", "pixel");
            config_.set("video", "scenery_sort", "off");
            config_.set("video", "draw_distance", "original");
            // GT4's own keys the engine's profile does not know: the same picture and sound on every machine.
            config_.set("video", "ray_tracing", "off");
            config_.set("video", "weather_effects", "full");
            config_.set("video", "texture_packs", "off");
            config_.set("video", "fps_resolution", "off");
            config_.set("video", "menu_models", "screen");
            config_.set("cameras", "race_views", "all");
            config_.set("cameras", "in_car_shake", "on");
            config_.set("audio", "voices", "");
            config_.set("audio", "interpolation", "");
            // The music (GT4's [music], not the engine profile's [options]): the game's own pieces from the list's start, or none.
            if (bc.music_mode != gt3r::benchmark::MusicMode::Inherit) {
                config_.set("music", "source", "game");
                config_.set("music", "next_race", "");
                config_.set("music", "race_song", "");
                config_.set("music", "list_position", "");
            }
            if (bc.music_mode == gt3r::benchmark::MusicMode::Off) config_.set("audio", "music_volume", "0");
        }
        if (bc.msaa_override) config_.set("video", "msaa", bc.msaa);
        if (bc.render_scale_override) config_.set("video", "render_scale", bc.render_scale);
        if (!bc.renderer_override.empty()) config_.set("video", "gpu", bc.renderer_override == "0" ? "off" : bc.renderer_override);
    }
    load_settings();
#if defined(SDL_PLATFORM_SWITCH)
    if (gt4r::platform::is_low_memory_applet()) {
        const gt4r::platform::MemoryInfo mem = gt4r::platform::memory_info();
        LOG_WARN("Switch: running in low-memory Applet/Album mode (%llu MB RAM) — install gt4r.nsp or hold R on a game for full 3.28 GB RAM",
                 (unsigned long long)(mem.available / (1024 * 1024)));
        if (video_.texture_packs) {
            video_.texture_packs = false;
            LOG_WARN("Switch: auto-disabled HD texture_packs in Applet mode to prevent out-of-memory crashes");
        }
    }
#endif
    if (mobile) video_.fullscreen = true; // (phones and tablets: the whole screen, without the system's bars)

    // A scripted run does not take the keyboard from whoever is at the machine: its window is never shown, or (--visible) opens
    // without becoming the active one and cannot be focused.
    if (scripted_) SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
    // (A picture's window in another shape, for checks: GT4R_WINDOW=1600x700.)
    int window_w = 1280, window_h = 720;
    if (const char* size = SDL_getenv("GT4R_WINDOW"); size && std::sscanf(size, "%dx%d", &window_w, &window_h) != 2) window_w = 1280, window_h = 720;
    // macOS: in full screen the menu bar comes down at the screen's top as in other apps.
    SDL_SetHint(SDL_HINT_VIDEO_MAC_FULLSCREEN_MENU_VISIBILITY, "1");
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight"); // phones and tablets: landscape, either way up
    // The Switch's window always carries an EGL surface, so SDL has to load EGL with the window
    // (the console's Mesa is a static library: the EGL entry points are linked into the NRO).
#if defined(__SWITCH__)
    constexpr SDL_WindowFlags gl_window = SDL_WINDOW_OPENGL;
#else
    constexpr SDL_WindowFlags gl_window = SDL_WindowFlags(0);
#endif
    window_ = SDL_CreateWindow(kAppName, std::clamp(window_w, 320, 8192), std::clamp(window_h, 180, 8192),
                               SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | gl_window |
                                   (mobile             ? SDL_WINDOW_FULLSCREEN
                                    : run_.windowless  ? SDL_WINDOW_HIDDEN | SDL_WINDOW_NOT_FOCUSABLE
                                    : scripted_        ? SDL_WINDOW_NOT_FOCUSABLE
                                    : video_.fullscreen ? SDL_WINDOW_FULLSCREEN
                                                        : SDL_WindowFlags(0)));
    if (!window_) {
        LOG_ERROR("Window creation failed: %s", SDL_GetError());
        return false;
    }
    if (!run_.windowless) set_window_icon(window_);
    gt3r::render::GpuOptions gpu;
    gpu.msaa = msaa(), gpu.anisotropy = video_.anisotropy, gpu.texture_compression = video_.texture_compression;
    gpu.scenery_sort = gt3r::render::scenery_sort_on(video_.scenery_sort, gt3r::platform::is_mobile());
    gpu.vsync = video_.vsync && !run_.windowless && !device_test;
    gpu.gles = video_.gpu == settings::Gpu::Gles || video_.gpu == settings::Gpu::GlesDriver;
    // The Vulkan pipelines built in one run, kept for the next (the Android build's SDL, android/fetch-sdl.sh; other builds' SDL
    // ignores it).
    gpu.pipeline_cache = user_data_dir() + "vulkan_pipelines.cache";
    gpu.angle = video_.gpu != settings::Gpu::GlesDriver;
    // A stencil for the cars' reflections per pixel (CarVisual::Options::frame_alpha), where the setting asks for it
    gpu.stencil = gt3r::render::wants_per_pixel(video_.car_reflections, gt3r::platform::is_mobile());
    bool use_gpu = video_.gpu != settings::Gpu::Off;
    for (int i = 1; i < argc; ++i)
        if (std::string(argv[i]) == "--no-gpu") use_gpu = false;
#if GT3R_XR
    if (use_gpu) xr_start(gpu, argc, argv); // (the device for a headset when there is one: app_xr.cpp)
    // The game's own file browser, where the system's file window cannot be used (the engine's platform/file_window.h): first in
    // a headset, which shows only the game's pages (and in a scripted run with GT4R_DIALOG=browser).
    gt3r::platform::set_game_file_browser([this](gt3r::platform::FileWindowRequest request, gt3r::platform::FileWindowAnswer answer) {
        push(make_file_browser_screen(std::move(request), std::move(answer)));
    });
    {
        const char* d = SDL_getenv("GT4R_DIALOG");
        gt3r::platform::set_game_file_browser_first(xr_ != nullptr || (d && SDL_strcmp(d, "browser") == 0));
    }
#else
    if (use_gpu) gpu_ = gt3r::render::GpuContext::create(window_, gpu);
#endif
    if (gpu_) {
        renderer_ = gpu_->renderer2d();
        // The device test's result for this GPU (app/device_test.cpp): its MSAA where the player chose none, before any
        // pipeline is built.
        device_text_ = gpu_->device_text();
        load_device_result();
        if (!device_test && msaa() != gpu_->msaa()) gpu_->set_msaa(msaa());
        if (device_test) device_test_setup();
        gpu_->warm_pipelines();
        // After Skip, use shadow maps until ray tracing is ready. Scripted runs and measurements need the final picture.
        gpu_->wait_for_ray_tracing(scripted_ || device_test || benchmark_);
        prepare_rendering_passes();
        switch_gpu::log_startup_summary();
#if GT3R_GLES
        if (gpu_->gles()) {
            LOG_INFO("GLES(Vol30): short_copies=%s, skip_last_copy=%s, swap_copies=%s%s",
                     gt3r::render::gles::short_copies_enabled() ? "on" : "off",
                     gt3r::render::gles::skip_last_copy_enabled() ? "on" : "off",
                     gt3r::render::gles::swap_copies_enabled() ? "on" : "off",
                     gt3r::render::gles::scissor_1x1_enabled() ? ", scissor_1x1=ON (DIAGNOSTIC)" : "");
        }
#endif
        if (!run_.windowless) gt3r::platform::keep_composited(window_); // (macOS: no switching between the display's two ways of showing a full screen)
    } else {
        if (use_gpu) LOG_WARN("3D drawing is not available; continuing with the 2D screens only");
        renderer_ = SDL_CreateRenderer(window_, nullptr);
        if (!renderer_) {
            LOG_ERROR("Renderer creation failed: %s", SDL_GetError());
            return false;
        }
        SDL_SetRenderVSync(renderer_, gpu.vsync ? 1 : 0);
    }
    ui_ = std::make_unique<Ui>(renderer_, gt3r::MenuTitle::GT4);
    layout_ui(false);
    reset_dynamic_scale();
    thermal_start();
    apply_frame_limit();
    log_display();
    // The picture the game starts with: the splash (packaging/splash.png), embedded inside the
    // binary itself so it cannot be deleted externally, shown before the disc is read, and fading
    // out when the game is ready. On Switch builds it is always enabled during interactive play
    // and ignores config.ini / GT4R_SPLASH=off.
    {
        const char* env = SDL_getenv("GT4R_SPLASH");
#ifdef __SWITCH__
        bool on = !run_.scripted;
        if (env && *env) {
            const std::string_view t(env);
            if (t == "1" || t == "on" || t == "yes" || t == "true") on = true;
        }
#else
        bool on = video_.splash && !run_.scripted;
        if (env && *env) {
            const std::string_view t(env);
            on = !(t == "0" || t == "off" || t == "no" || t == "false");
        }
#endif
        if (on && splash_.load(renderer_)) {
            splash_active_ = true;
            splash_.draw(renderer_, 255.0f);
            if (!run_.windowless) SDL_RenderPresent(renderer_);
            LOG_INFO("Boot splash: the picture the game starts with");
        }
    }
    memory_log_.startup(SDL_GetTicksNS());

    input::register_extra_controls(); // (Nitrous: its default goes into the layouts the bindings are made from)
    input::register_original_race_copy();
    input_ = std::make_unique<gt3r::InputManager>();
    {
        // Heal legacy Switch default RY=pad.lefty in config_ too so saving config.ini drops it permanently.
        if (config_.find("player1.race")) input::apply_platform_defaults(config_);
        gt3r::IniDocument controls = config_; // (our words for the original's layouts as the engine has them)
        input::translate_config(controls);
        input::apply_platform_defaults(controls); // (the Switch's own controls: its triggers are digital)
        input_->load(controls);
    }
    input::log_controllers();
    // The on-screen controls: phones and tablets (GT4R_TOUCH=1: on a computer too, shown, for pictures).
    if (const char* t = SDL_getenv("GT4R_TOUCH"); mobile || (t && *t == '1')) {
        touch_ui_ = true;
        touch_.load(config_);
        touch_.controls().configure(place_touch_top(touch_.controls().config(), touch_top_));
        if (!mobile) touch_.controls().note_touch();
    }
#if GT3R_XR
    if (xr_) touch_ui_ = false; // (the controllers, never the on-screen ones)
#endif
    audio_ = std::make_unique<gt3r::AudioEngine>(sound_settings_.device);
    apply_sound();
    dialog_mutex_ = SDL_CreateMutex();

    std::string disc_path;
    gt3r::LaunchSession online;
    // The program's own arguments start after its name; where it has none (a console, a
    // phone), the file's first argument - the disc image - is the first one.
    for (int i = file_args_from == 0 ? 0 : 1; i < argc; ++i) {
        const std::string a = argv[i];
        const bool has_value = i + 1 < argc;
        if (a == "--host") online = {gt3r::LaunchSession::Kind::Host, {}, {}};
        else if (a == "--join" && has_value) online = {gt3r::LaunchSession::Kind::Join, argv[++i], {}};
        else if (std::string server, code; gt3r::net::parse_join_link(a, server, code)) // gt4r://join/<CODE>
            online = {gt3r::LaunchSession::Kind::Join, code, server, true};
        else if (a == "--browse" && has_value) browse_ = argv[++i];
        else if (a == "--shot" && has_value) shot_path_ = argv[++i];
        else if (a == "--screen" && has_value) start_ = argv[++i];
        else if (a == "--shot-frame" && has_value) shot_frame_ = std::atoi(argv[++i]);
        else if (a == "--shot-frames") {
            if (!has_value || (shot_frames_ = parse_shot_frames(argv[++i])).empty()) {
                LOG_ERROR("--shot-frames needs increasing positive frame numbers separated by commas");
                return false;
            }
        }
        else if (a == "--record" && has_value) recorder_ = std::make_unique<VideoRecorder>(argv[++i]);
        else if (a == "--record-frames" && has_value) record_frames_ = std::atoi(argv[++i]);
        else if (a == "--stats" && has_value) stats_path_ = argv[++i];
        else if (a == "--fast") paced_ = false;
        else if (a == "--sweep" && has_value) sweep_ = argv[++i];
        else if (a == "--sweep-out" && has_value) sweep_out_ = argv[++i];
        else if (a == "--pace" && has_value) ++i; // (run_)
        else if ((a == "--benchmark" || a == "--benchmark-out" || a == "--benchmark-warmup" || a == "--benchmark-timeout" ||
                  a == "--benchmark-settings" || a == "--benchmark-music" || a == "--msaa" || a == "--render-scale") &&
                 has_value)
            ++i; // (benchmark_)
        else if (a == "--gles" || a == "--gles-driver" || a == "--no-gpu" || a == "--visible" || a == "--headless") {}
        else if ((a == "--device-test" || a == "--device-test-size" || a == "--device-test-at") && has_value) ++i; // (device_test_args)
        else if (a == "--env" && has_value) ++i;  // (args.txt's, taken above)
        else if (a == "--selfcheck") selfcheck_on_ = true;   // the hardware's own report
        else if (a == "--keys" && has_value) {
            // "@<file>" among the keys: the keys of that file there (files may name files).
            std::function<void(const std::string&, int)> add = [&](const std::string& text, int depth) {
                for (std::string& k : parse_key_script(text)) {
                    if (k[0] != '@') {
                        keys_.push_back(std::move(k));
                        continue;
                    }
                    const std::optional<Bytes> file = depth < 8 ? gt3r::read_host_file(k.substr(1)) : std::nullopt;
                    if (!file) LOG_WARN("--keys: could not read %s", k.c_str() + 1);
                    else add(std::string(file->begin(), file->end()), depth + 1);
                }
            };
            add(argv[++i], 0);
        } else if (!a.empty() && a[0] != '-') disc_path = a;
    }
    if (selfcheck_on_) {
        // The check runs a race: the pad's own controls are what it measures. The stick up
        // for the first seconds, down for the next ones.
        if (!SDL_getenv("GT4R_RACE"))
            SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "GT4R_RACE",
                                       "course=tsukuba,car=ka_01,cars=6,view=chase,drive=pad,start=none,mt=0,skip=0,paint=1,hud=1", true);
        if (start_.empty()) start_ = "race";
        selfcheck_.start(config_);
        LOG_INFO("Self-check: the right stick up for the first seconds, down for the next ones; the report goes to selfcheck.txt");
    }
    if (scripted_) keep_pace_in_background();
    if (recorder_) apply_sound(); // (no music in a recording)
    if (!shot_frames_.empty() && shot_path_.empty()) {
        LOG_ERROR("--shot-frames requires --shot <out.png>");
        return false;
    }
#if defined(SDL_PLATFORM_ANDROID)
    // Files may have returned to a fresh process. Its answer takes priority over the remembered disc.
    if (disc_path.empty() && !device_test) disc_picker_.take(disc_path, last_error_);
#endif
    if (disc_path.empty()) disc_path = config_.get("game", "disc").value_or("");
#if defined(SDL_PLATFORM_SWITCH)
    // Prefer built-in unpacked RomFS discs (romfs:/discs/*.gt4d) if no disc is configured yet OR if
    // a previously saved SD-card ISO path is gone (e.g. after upgrading to the all-in-one big NSP).
    if (disc_path.empty() || !gt3r::disc_image_exists(disc_path)) {
        const std::vector<std::string> found = folder_discs();
        if (!found.empty()) {
            disc_path = found.front();
        } else {
            for (const char* def : {"sdmc:/switch/gt4r/gt4.iso", "sdmc:/switch/gt4r/prologue.iso",
                                    "sdmc:/switch/gt4r/tt.iso", "sdmc:/switch/gt4r/gt3.iso"}) {
                if (gt3r::disc_image_exists(def)) {
                    disc_path = def;
                    break;
                }
            }
        }
    }
#endif
    if (!disc_path.empty()) last_error_ = open_disc(disc_path);
    if (benchmark_) {
        if (disc_ && (gpu_ || !use_gpu)) push(make_benchmark_race_screen(*this, benchmark_.get()));
        else benchmark_->fail("benchmark needs a disc image"), quit_ = true;
        last_ticks_ = start_ticks_ = SDL_GetTicksNS();
        return true;
    }
    if (device_test) { // the test's copy: its scene only
        if (disc_ && gpu_) device_test_scene(), push(make_race_screen(*this));
        else LOG_WARN("Device test: no disc or no 3D renderer"), quit_ = true;
        last_ticks_ = start_ticks_ = SDL_GetTicksNS();
        return true;
    }
    if (disc_) {
        push(make_hub_screen());
        if (!sweep_.empty()) push(make_sweep_screen(sweep_, sweep_out_.empty() ? std::string("sweep") : sweep_out_));
        else if (!browse_.empty()) push(make_browser_screen(browse_));
        else if (start_ == "menus") push(make_menu_viewer(*this));
        else if (start_ == "race") push(make_race_screen(*this));
        else if (start_ == "online") push(make_online_script_screen(*this));
        else if (start_ == "controls") push(make_controls_screen(*this));
        // --host / --join <code>: the home screen's Online battle, the session opened on the lobby's first page
        // (app/online_lobby.h in the engine).
        else if (start_.empty() && online.kind != gt3r::LaunchSession::Kind::None) {
            gt3r::request_launch_session(online);
            push(make_online_game_screen(*this));
        }
        else if (start_ == "saveeditor") push(make_save_editor(*this));
        else if (start_ == "database") push(make_database_screen(*this));
        else if (start_ == "achievements") push(make_achievements_screen());
        else if (start_ == "settings") push(make_settings_screen(*this));
        else if (start_ == "quickrace") push(make_quick_race_screen(*this));
        else if (start_ == "eventcreator") push(make_event_creator_screen(*this));
        else if (start_ == "campaigncreator") push(make_campaign_creator_screen(*this));
        else if (start_ == "cameraeditor") { // the camera editor: a new camera, or GT4R_CAMERA_EDITOR=<id>'s
            std::vector<gt3r::race::CustomCamera> cams = gt3r::race::load_custom_cameras(config_);
            const char* id = SDL_getenv("GT4R_CAMERA_EDITOR");
            if (const gt3r::race::CustomCamera* saved = id ? gt3r::race::find_custom_camera(cams, std::atoi(id)) : nullptr) {
                push(make_camera_editor_screen(*this, *saved, false));
            } else {
                gt3r::race::CustomCamera c;
                c.id = gt3r::race::new_custom_camera_id(cams), c.name = gt3r::race::new_custom_camera_name(cams);
                push(make_camera_editor_screen(*this, std::move(c), true));
            }
        }
        else if (start_ == "cars" || start_ == "courses") { // (Developer tools' first items: Cars, Courses)
            push(make_hub_screen(true));
            const std::vector<std::string> to = start_ == "cars" ? std::vector<std::string>{"cross"} : std::vector<std::string>{"down", "cross"};
            keys_.insert(keys_.begin(), to.begin(), to.end());
        }
        // A launch with a disc and nothing else asked for: the game from power on, the home
        // screen under it ([game] start = hub: the home screen).
        else if (start_ == "game" || (start_.empty() && config_.get("game", "start").value_or("game") != "hub")) push(make_game_screen(*this));
        show_disc_notice();
    } else push(make_setup_screen());
    // The update check and the Discord status: scripted runs reach neither unless asked (GT4R_UPDATE_CHECK=1, GT4R_DISCORD=1).
    const char* uc = SDL_getenv("GT4R_UPDATE_CHECK");
    const char* dc = SDL_getenv("GT4R_DISCORD");
    updates().startup(*this, !scripted_ || (uc && *uc == '1'));
    discord_status().startup(*this, !scripted_ || (dc && *dc == '1'));
    // GT4R_DEVICE_TEST=1 (checks): the device test starts with the game, as Settings' button starts it.
    if (const char* t = SDL_getenv("GT4R_DEVICE_TEST"); t && *t == '1') start_device_test();
    last_ticks_ = start_ticks_ = SDL_GetTicksNS();
    return true;
}

bool App::screen_presence(net::PresenceText& t) {
    for (auto it = screens_.rbegin(); it != screens_.rend(); ++it)
        if ((*it)->presence(*this, t)) return true;
    return false;
}

std::vector<std::string> App::parse_key_script(std::string_view text) {
    std::vector<std::string> keys;
    for (std::string_view line : gt3r::split(text, '\n')) {
        if (const size_t hash = line.find('#'); hash != std::string_view::npos) line = line.substr(0, hash);
        for (std::string_view k : gt3r::split(line, ','))
            if (const std::string_view t = gt3r::trim(k); !t.empty()) keys.emplace_back(t[0] == '@' || t.substr(0, 5) == "drop:" || t.substr(0, 5) == "type:" || t.substr(0, 9) == "typefile:" ? std::string(t) : gt3r::to_lower(t)); // (a file's name as written)
    }
    return keys;
}

std::string App::open_disc(const std::string& path) {
    // A path that an older version of the port wrote down broken ("/sdmc:/gt4/gt4.iso", the
    // folder the game runs in put in front of the device) names the card all the same: the
    // device path of it is the one that is there.
    const std::string fixed = repaired_device_path(path);
    if (fixed != path) LOG_WARN("The disc path %s was written down broken; using %s", path.c_str(), fixed.c_str());
    if (gt3r::probe_disc_engine(fixed) == gt3r::DiscEngine::Gt3) {
        std::string saved = fixed;
        if (!is_absolute_path(fixed)) {
            if (char* real = SDL_GetCurrentDirectory(); real && !path.empty())
                saved = std::string(real) + path, SDL_free(real);
            else SDL_free(real);
        }
        std::vector<std::string> recent = recent_discs();
        for (std::string& r : recent) r = repaired_device_path(r);
        config_.set("game", "disc", saved);
        gt3r::platform::save_recent_discs(config_, gt3r::platform::push_recent_disc(std::move(recent), saved));
        save_config();
        LOG_INFO("Detected GT3 / GT Concept disc %s; requesting handoff to GT3R engine", saved.c_str());
        gt3r::request_engine_handoff(gt3r::DiscEngine::Gt3, saved);
        return {};
    }
    std::unique_ptr<Disc> disc;
    try {
        disc = Disc::open(fixed);
    } catch (const std::exception& e) {
        LOG_WARN("Could not open %s: %s", fixed.c_str(), e.what());
        return e.what();
    }
    // The screens go first: they read the disc on threads of their own (a menu car's files, a race's results), which
    // their destruction waits for.
    gt3r::flight_recorder::record("screen", "clear (another disc)");
    gt3r::clear_screens(pending_); // (above the stack's: first)
    gt3r::clear_screens(screens_);
    if (audio_) audio_->stop_music(); // (it streams from the disc being closed)
    forget_disc_music();
    course_ahead_.forget();
    sound_.reset();
    gt3r::ui_font::set_borrowed_font({});
    vfs_.reset();
    db_.reset(), db_tried_ = false;
    campaigns_.reset(), playing_campaign_.reset();
    achievements.close_disc();
    disc_ = std::move(disc);
    load_achievements_ = true;
    disc_->prepare_program(); // (on a thread: the menus and the races read its tables)
    if (!own_games_folder(disc_->info()).empty()) host::make_dirs(games_dir());
    vfs_ = std::make_unique<gt3r::Vfs>(&disc_->volume());
    vfs_->set_wheel_dirs({"wheel/lod/", "wheel/menu/"}); // (mod wheels' rims served where the disc keeps its: formats/db/mod_wheels.h)
    vfs_->set_course_recipes(course::mod_course_recipes(&disc_->volume())); // (the mods' course recipes at crs/<label>: formats/course/course_recipe.h)
    vfs_->scan_mods(mods_dir(), &config_, false);
#if defined(SDL_PLATFORM_SWITCH)
    vfs_->scan_mods("romfs:/mods", &config_, true);
    if (switch_dlc2_mounted_) vfs_->scan_mods("dlc2:/mods", &config_, true);
    if (gt3r::switch_dlc_mounted(3) && gt3r::host_is_directory("dlc3:/mods")) vfs_->scan_mods("dlc3:/mods", &config_, true);
#endif
    if (const char* extra_mods = SDL_getenv("GT4R_EXTRA_MODS_DIR"); extra_mods && *extra_mods)
        vfs_->scan_mods(extra_mods, &config_, true);
    apply_mod_effects(); // (compiled on a thread: the Building shaders page counts them)
    pcsx2_relister_.start(*vfs_);
    gt3r::ui_font::set_borrowed_font(disc_letters(*vfs_, disc_->info().language));
    use_texture_packs();
    // Remembered as an absolute path, so a launch from another folder finds it. A path with
    // a device in front ("sdmc:/gt4/gt4.iso") is absolute already: the folder the game
    // runs in put in front of it would be a path that is not there.
    std::string saved = fixed;
    if (!is_absolute_path(fixed)) {
        if (char* real = SDL_GetCurrentDirectory(); real && !path.empty())
            saved = std::string(real) + path, SDL_free(real);
        else SDL_free(real);
    }
    // The disc opened at the next start, the list of the discs opened, what this one is.
    const DiscInfo& d = disc_->info();
    gt3r::flight_recorder::record("disc", "open %s (%s%s)", d.serial.c_str(), d.region.c_str(), d.game == Game::Prologue ? ", Prologue" : "");
    const std::string before = config_.serialize();
    std::vector<std::string> recent = recent_discs();
    for (std::string& r : recent) r = repaired_device_path(r); // (the ones an older build wrote down broken)
    config_.set("game", "disc", saved);
    gt3r::platform::save_recent_discs(config_, gt3r::platform::push_recent_disc(std::move(recent), saved));
    gt3r::platform::save_disc_record(config_, saved, {d.serial, d.version, "", d.digest, d.key, d.description, d.verified, d.modified});
    if (config_.serialize() != before) save_config();
    return {};
}

audio::AppSound* App::sound() {
    if (!sound_ && audio_ && vfs_) sound_ = std::make_unique<audio::AppSound>(*audio_, *vfs_), apply_sound();
    return sound_.get();
}

db::SpecDb* App::db() {
    if (!db_tried_ && vfs_) {
        db_tried_ = true;
        gt3r::Vfs* vfs = vfs_.get();
        try {
            db_ = std::make_unique<db::SpecDb>([vfs](const std::string& path) { return vfs->read(path); },
                                               [vfs](const std::string& dir) { return vfs->list_dir(dir); });
            db_->set_campaign(playing_campaign_);
            if (disc_ && disc_->info().game == Game::GT4) try { // (a mod car's maker by its name: the program's makers)
                    const std::shared_ptr<const gt3r::CoreImage> image = disc_->program_image();
                    const menu::ProgramTables names = menu::ProgramTables::of(image);
                    db_->set_names(names.makers, names.tuners, names.countries); // (the mods' makers numbered after them)
                    db_->set_dealer_lists(menu::dealer_lists_file(disc_->info().region)); // (the Mods page's dealer warnings)
                } catch (const std::exception& e) {
                    LOG_WARN("Car makers: %s", e.what());
                }
            gt3r::race::set_custom_paints(race::load_car_liveries(*db_, *vfs)); // (the mods' liveries: by the cars' paints)
        } catch (const std::exception& e) {
            LOG_WARN("Car database: %s", e.what());
        }
    }
    return db_.get();
}

void App::save_config() {
    if (device_testing() || benchmark_) return; // (the test's copy / benchmark changes settings in memory only)
    if (!config_.save(config_path_)) LOG_WARN("Could not save %s", config_path_.c_str());
}

void App::set_language(UiLang lang) {
    set_ui_lang(lang);
    config_.set("game", "language", ui_lang_code(lang));
    save_config();
}

std::vector<std::string> App::folder_discs() const {
    std::vector<std::string> out;
    auto add_unique = [&](std::string path) {
        if (path.empty() || !gt3r::disc_image_exists(path)) return;
        for (const std::string& existing : out)
            if (gt3r::platform::same_disc_path(existing, path)) return;
        out.push_back(std::move(path));
    };
    auto scan_dir = [&](const std::string& dir, bool descend) {
        std::string base = dir;
        if (!base.empty() && base.back() != '/' && base.back() != '\\') base += '/';
        for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(base)) {
            if (e.name.empty() || e.name[0] == '.') continue;
            const std::string lower = gt3r::to_lower(e.name);
            const std::string full = base + e.name;
            if (e.dir) {
                // FAT32 split-image folder (e.g. gt4.iso/00 + 01), even without Horizon Archive bit.
                if (gt3r::host_path_exists(full + "/00") && !gt3r::host_is_directory(full + "/00")) {
                    add_unique(full);
                    continue;
                }
                if (descend && lower != "mods" && lower != "music" && lower != "saves" &&
                    lower != "screenshots" && lower != "textures" && lower != "mods-staging" && lower != "exports") {
                    for (const gt3r::HostDirEntry& sub : gt3r::host_dir_entries(full)) {
                        if (sub.name.empty() || sub.name[0] == '.') continue;
                        const std::string sub_lower = gt3r::to_lower(sub.name);
                        const std::string sub_full = full + "/" + sub.name;
                        if (sub.dir) {
                            if (gt3r::host_path_exists(sub_full + "/00") && !gt3r::host_is_directory(sub_full + "/00"))
                                add_unique(sub_full);
                        } else if (sub_lower.size() > 7 && (sub_lower.ends_with(".iso.00") || sub_lower.ends_with(".chd.00"))) {
                            add_unique(full + "/" + sub.name.substr(0, sub.name.size() - 3));
                        } else if (sub_lower.size() > 5 && sub_lower.ends_with(".gt4d")) {
                            add_unique(sub_full);
                        } else if (sub_lower.size() > 4 && (sub_lower.ends_with(".iso") || sub_lower.ends_with(".chd"))) {
                            add_unique(sub_full);
                        }
                    }
                }
                continue;
            }
            if (lower.size() > 7 && (lower.ends_with(".iso.00") || lower.ends_with(".chd.00"))) {
                add_unique(base + e.name.substr(0, e.name.size() - 3));
            } else if (lower.size() > 5 && lower.ends_with(".gt4d")) {
                add_unique(full);
            } else if (lower.size() > 4 && (lower.ends_with(".iso") || lower.ends_with(".chd"))) {
                add_unique(full);
            }
        }
    };
#if defined(SDL_PLATFORM_SWITCH)
    scan_dir("romfs:/discs/", false);
    if (gt3r::switch_dlc_mounted(3)) scan_dir("dlc3:/discs/", false);
    if (gt3r::switch_dlc_mounted(4)) scan_dir("dlc4:/discs/", false);
#endif
    scan_dir(data_dir_, true);
    return out;
}

void App::show_open_dialog() {
    if (scripted_ && !gt3r::platform::game_file_browser_first()) { // (no window over whoever is at the machine: GT4R_DIALOG is the answer)
        if (const char* path = SDL_getenv("GT4R_DIALOG")) request_disc(path);
        return;
    }
#if defined(SDL_PLATFORM_ANDROID)
    disc_picker_.start(last_error_);
#else
#if defined(SDL_PLATFORM_IOS)
    // iOS: the Files app's picker (SDL has no file dialog there); the image is read where it is, never copied.
    if (gt3r::platform::show_document_picker(window_, kDiscFilters, SDL_arraysize(kDiscFilters), [this](std::string path) {
            if (!path.empty()) request_disc(std::move(path));
        }))
        return;
#endif
    gt3r::platform::FileWindowRequest request; // SDL's window, or the game's own browser
    request.extensions = gt3r::platform::filter_extensions(kDiscFilters, int(SDL_arraysize(kDiscFilters)));
    request.title = "Choose a disc image";
    if (const std::vector<std::string> recent = recent_discs(); !recent.empty()) request.browse_start = recent.front();
    gt3r::platform::show_file_window(window_, request, kDiscFilters, int(SDL_arraysize(kDiscFilters)), [this](std::string path, std::string) {
        if (!path.empty()) request_disc(std::move(path));
    });
#endif
}

void App::request_disc(std::string path) {
    SDL_LockMutex(dialog_mutex_);
    dialog_result_ = std::move(path);
    SDL_UnlockMutex(dialog_mutex_);
}

void App::apply_screen_changes() {
    if (pops_ || !pending_.empty()) pointer_.clear();
    gt3r::apply_screen_changes(screens_, pending_, pops_); // (each change a recent event)
}

// --keys: each name is a pad button held for two frames and let go for six ("select+start": both
// together); "waitN" is N
// frames without a press; "enter" and "delete" the keyboard's keys; "shot:<name>" a picture; "quit" ends the run. The race's controls
// are held from their token until another changes them: "gas=<0..1>" (the throttle, Cross's
// pressure), "brake=<0..1>" (Square's), "steer=<-1..1>" (the left stick, left negative),
// "reverse=<0..1>" (Triangle's), "handbrake=0|1" (Circle), "release" (all let go). The second
// player's: the same names with a 2 ("gas2=1"), and "p2:<button>" pressed on his pad.
gt3r::PadState App::scripted_keys() {
    gt3r::PadState pad;
    while (key_ < keys_.size()) { // the tokens that take no frame
        const std::string& k = keys_[key_];
        const size_t eq = k.find('=');
        if (k == "quit") {
            quit_ = true, ++key_;
            return pad;
        }
        if (k == "f12") { // a screenshot, as the key takes one
            screenshot_wanted_ = true, ++key_;
            continue;
        }
        if (k == "enter" || k == "delete") { // the keyboard's Enter (a text field's "done") or Delete key, down and up
            ++key_;
            const bool enter = k == "enter";
            for (const SDL_EventType type : {SDL_EVENT_KEY_DOWN, SDL_EVENT_KEY_UP}) {
                SDL_Event e{};
                e.type = type, e.key.key = enter ? SDLK_RETURN : SDLK_DELETE, e.key.scancode = enter ? SDL_SCANCODE_RETURN : SDL_SCANCODE_DELETE;
                e.key.down = type == SDL_EVENT_KEY_DOWN;
                event(e);
            }
            continue;
        }
        if (k == "release") {
            drive_ = {}, drive2_ = {}, ++key_;
            continue;
        }
        if (eq == std::string::npos || k.compare(0, 5, "shot:") == 0) break;
        std::string name = k.substr(0, eq);
        // ("gas2=", "steer2=" ..: the second pad's; "l2=" and "r2=" are buttons.)
        const bool second = name.size() > 2 && name.back() == '2';
        if (second) name.pop_back();
        ScriptedDrive& drive = second ? drive2_ : drive_;
        const float v = float(std::atof(k.c_str() + eq + 1));
        if (name == "gas" || name == "throttle") drive.gas = std::clamp(v, 0.0f, 1.0f);
        else if (name == "brake") drive.brake = std::clamp(v, 0.0f, 1.0f);
        else if (name == "steer") drive.steer = std::clamp(v, -1.0f, 1.0f);
        else if (name == "reverse") drive.reverse = std::clamp(v, 0.0f, 1.0f);
        else if (name == "handbrake") drive.handbrake = v != 0;
        else if (name == "lx" || name == "ly" || name == "rx" || name == "ry") drive.sticks[name[0] == 'l' ? (name[1] == 'x' ? 0 : 1) : (name[1] == 'x' ? 2 : 3)] = std::clamp(v, -1.0f, 1.0f);
        else {
            // A button held ("l1=1" .. "l1=0"): the photo mode's.
            std::string button = name;
            button[0] = char(std::toupper(static_cast<unsigned char>(button[0])));
            if (button.size() == 2) button[1] = char(std::toupper(static_cast<unsigned char>(button[1])));
            if (const auto b = gt3r::pad_button_from_name(button)) {
                const u16 bit = u16(1u << unsigned(*b));
                drive.held = u16(v != 0 ? drive.held | bit : drive.held & ~bit);
            } else LOG_WARN("--keys: no control named %s", name.c_str());
        }
        ++key_, key_frames_ = 0;
    }
    press2_ = {};
    if (key_ < keys_.size()) {
        const std::string& whole = keys_[key_];
        const bool second = whole.compare(0, 3, "p2:") == 0;
        const std::string k = second ? whole.substr(3) : whole;
        gt3r::PadState& to = second ? press2_ : pad;
        const bool wait = k.compare(0, 4, "wait") == 0;
        if (pointer_token(k)) { // the mouse
            ++key_, key_frames_ = 0;
            return pad;
        }
        if (k.compare(0, 5, "drop:") == 0) { // a file dropped on the window
            SDL_Event e{};
            const std::string path = k.substr(5);
            ++key_, key_frames_ = 0;
            e.type = SDL_EVENT_DROP_FILE, e.drop.data = path.c_str();
            event(e);
            return pad;
        }
        if (k.compare(0, 5, "type:") == 0 || k.compare(0, 9, "typefile:") == 0) { // text typed on a keyboard (typefile: a file's, read then)
            SDL_Event e{};
            std::string text = k.substr(5);
            if (k[4] == 'f') {
                const std::optional<Bytes> file = gt3r::read_host_file(k.substr(9));
                text = file ? std::string(gt3r::trim(std::string_view(reinterpret_cast<const char*>(file->data()), file->size()))) : std::string();
                if (!file) LOG_WARN("--keys: could not read %s", k.c_str() + 9);
            }
            for (size_t at; (at = text.find("\\n")) != std::string::npos;) text.replace(at, 2, "\n"); // ("\n": Enter)
            ++key_, key_frames_ = 0;
            e.type = SDL_EVENT_TEXT_INPUT, e.text.text = text.c_str();
            event(e);
            return pad;
        }
        if (k.compare(0, 5, "shot:") == 0) { // a picture of this frame, then the next key
            key_shot_ = k.substr(5), ++key_, key_frames_ = 0;
            return pad;
        }
        const int frames = wait ? std::max(1, std::atoi(k.c_str() + 4)) : 8;
        if (!wait && key_frames_ < 2) {
            for (std::string_view part : gt3r::split(k, '+')) { // "select+start": together
                std::string name(part);
                if (name.empty()) continue;
                name[0] = char(std::toupper(static_cast<unsigned char>(name[0])));
                if (name.size() == 2) name[1] = char(std::toupper(static_cast<unsigned char>(name[1]))); // "L1"
                if (const auto b = gt3r::pad_button_from_name(name)) {
                    to.buttons |= u16(1u << unsigned(*b));
                    to.pressure[size_t(*b)] = 255;
                } else if (key_frames_ == 0) {
                    LOG_WARN("--keys: no button named %s", name.c_str());
                }
            }
        }
        if (++key_frames_ >= frames) ++key_, key_frames_ = 0;
    }
    return pad;
}

SDL_AppResult App::iterate() {
#if defined(SDL_PLATFORM_IOS)
    if (!display_link_.due(SDL_GetTicksNS(), rates_.update)) return quit_ ? SDL_APP_SUCCESS : SDL_APP_CONTINUE;
#endif
#if GT3R_XR
    if (const std::optional<SDL_AppResult> r = xr_begin_frame()) return *r; // (the headset's frame: app_xr.cpp)
#endif
    const Uint64 now = SDL_GetTicksNS();
    gt3r::hitch::work = {};
    double wall_ms = double(now - last_ticks_) / 1e6; // since the last frame (since its wait, where the frames are held to a pace)
    double dt = std::min(wall_ms / 1e3, 0.1);
    last_ticks_ = now;
    if (run_.pace != 0) { // no display holds the frames: this does
        const double rate = run_.pace > 0 ? run_.pace : refresh_rate() > 0 ? refresh_rate() : settings::RunMode::kPace;
        if (wall_ms < 1000.0 / rate) SDL_DelayPrecise(Uint64((1000.0 / rate - wall_ms) * 1e6)), last_ticks_ = SDL_GetTicksNS();
        dt = std::min(wall_ms / 1e3 + double(last_ticks_ - now) / 1e9, 0.1);
    }
#if GT3R_XR
    if (xr_dt_ > 0) dt = std::min(xr_dt_, 0.1);
#endif
    idle_cursor(now);
    poll_device_test();
    if (!sweep_.empty()) dt = 1.0 / 60.0; // (a sweep's frames: a 60th of a second each, as fast as they come)
    if (!shot_path_.empty() || recorder_) {
        // Pictures do not depend on the machine's speed: a frame is a 60th of a second, and the
        // frames are held to that pace so what runs by the clock (the menus' movies) keeps step.
        // (A recording held to the clock keeps its own schedule: video_recorder.h.)
        dt = 1.0 / 60.0;
        if (paced_ && !(recorder_ && recorder_->realtime()) && wall_ms < 1000.0 / 60.0) {
            SDL_DelayPrecise(Uint64((1000.0 / 60.0 - wall_ms) * 1e6));
            last_ticks_ = SDL_GetTicksNS();
            if (const double slept = double(last_ticks_ - now) / 1e6; slept > 250) LOG_WARN("Frame %d: a wait of %.1f ms took %.0f ms", frame_, 1000.0 / 60.0 - wall_ms, slept);
        }
    }
    frame_time_ns_ += Uint64(dt * 1e9);
    gt3r::global_profiler().begin_frame();
    if (sound_) sound_->update();
    // A frame that came long after the last one ended: the time went outside the frame's work.
    if (end_ticks_ && double(now - end_ticks_) / 1e6 > 250) {
        const double gap_ms = double(now - end_ticks_) / 1e6;
        LOG_WARN("Frame %d: %.0f ms between frames", frame_, gap_ms);
#if defined(SDL_PLATFORM_SWITCH) || defined(__SWITCH__)
        if (gap_ms > 500.0) {
            gt3r::clear_packed_file_cache();
            if (switch_dlc1_mounted_ && !gt3r::host_is_directory("dlc1:/discs")) {
                romfsUnmount("dlc1");
                switch_dlc1_mounted_ = mount_switch_dlc(kSwitchDlc1Id, "dlc1");
                gt3r::set_switch_dlc_mounted(1, switch_dlc1_mounted_);
            }
            if (switch_dlc2_mounted_ && !gt3r::host_is_directory("dlc2:/mods")) {
                romfsUnmount("dlc2");
                switch_dlc2_mounted_ = mount_switch_dlc(kSwitchDlc2Id, "dlc2");
                gt3r::set_switch_dlc_mounted(2, switch_dlc2_mounted_);
            }
            if (gt3r::switch_dlc_mounted(3) && !gt3r::host_is_directory("dlc3:/discs")) {
                romfsUnmount("dlc3");
                gt3r::set_switch_dlc_mounted(3, mount_switch_dlc(kSwitchDlc3Id, "dlc3"));
            }
            if (gt3r::switch_dlc_mounted(4) && !gt3r::host_is_directory("dlc4:/discs")) {
                romfsUnmount("dlc4");
                gt3r::set_switch_dlc_mounted(4, mount_switch_dlc(kSwitchDlc4Id, "dlc4"));
            }
            if (gpu_) reset_dynamic_scale();
            LOG_INFO("Switch wake/resume (%.0f ms gap): restored 3D scale and refreshed pack handles", gap_ms);
        }
#endif
    }

    std::string chosen, mod;
    SDL_LockMutex(dialog_mutex_);
    chosen.swap(dialog_result_);
    mod.swap(dropped_mod_);
    SDL_UnlockMutex(dialog_mutex_);
#if defined(SDL_PLATFORM_ANDROID)
    if (disc_picker_.pending()) disc_picker_.take(chosen, last_error_);
#endif
    if (!mod.empty() && disc_) push(make_settings_screen(*this, kModsPage, mod)); // a .zip dropped: the Mods page installs it
    if (!chosen.empty()) {
        last_error_ = open_disc(chosen);
        if (gt3r::engine_handoff_pending()) return SDL_APP_CONTINUE;
        if (last_error_.empty()) {
            push(make_hub_screen());
            if (config_.get("game", "start").value_or("game") != "hub") push(make_game_screen(*this)); // the game from power on
            show_disc_notice();
        }
    }

    apply_screen_changes();
    updates().poll(*this);
    if (vfs_ && pcsx2_relister_.finish(*vfs_)) use_texture_packs(); // (a registered pack's pictures changed)
    music_.poll();
    // (the song a run ended on, for the next run's [music] next_race = same, and the next start's)
    if (const std::string last = music_.last_song().text(); !last.empty() && last != config_.get("music", "race_song").value_or("")) {
        config_.set("music", "race_song", last);
        config_.set("music", "list_position", std::to_string(music_.list_position()));
        save_config();
    }
    // A career can be restored by a screen destructor, including during
    // shutdown or a disc change. Only open a new set on a live app update.
    if (load_achievements_ && disc_ && !playing_campaign_) {
        load_achievements_ = false;
        const std::vector<gt3r::Iso9660*> fss = disc_->file_systems();
        if (!fss.empty() && fss.front())
            achievements.open_disc(fss.front()->sectors(), race::gt4_achievements(disc_->info()));
    }
    achievements.idle(dt);
    discord_status().frame(*this, screens_.empty() ? nullptr : screens_.back().get());
    // A Skip press belongs to the wait through the end of this frame.
    const bool was_waiting = shader_wait_.active();
    const bool had_dialog = updates().modal();
    updates().frame(*this, !was_waiting && !screens_.empty() && screens_.back()->update_prompts());
    const bool modal = updates().modal();
    if (modal && (!had_dialog || !updates().dialog_open())) {
        // Neither the notice nor the page below it should inherit a contact.
        pointer_.clear();
        if (!screens_.empty()) screens_.back()->cancel_contact();
    }
    const Uint64 input_start = SDL_GetTicksNS();
    if (touch_ui_) { // (player 1's pad from the on-screen controls, under what a script presses)
        const Screen* top = screens_.empty() ? nullptr : screens_.back().get();
        const TouchTop buttons = top && !modal ? top->touch_top(touch_.controls()) : TouchTop{};
        if (buttons != touch_top_) {
            touch_top_ = buttons;
            touch_.controls().configure(place_touch_top(touch_config(), buttons));
        }
        touch_.controls().set_extra_button(!modal && top && top->touch_nitrous() ? int(input::kNitrousControl) : -1, "NOS");
        touch_.controls().set_switches(!modal && top ? top->touch_switches() : gt3r::TouchSwitches{});
        touch_.update(dt, modal || !top || was_waiting || device_testing() ? gt3r::TouchLayout::None : top->touch_layout(), !modal && top && top->touch_fades(), *input_);
    }
    gt3r::PadState scripted = scripted_keys();
    if (back_pressed_) { // (Android's back button, this frame only)
        back_pressed_ = false;
        if (device_testing()) quit_ = true; // (shutdown says the test was stopped)
        const Screen* top = screens_.empty() ? nullptr : screens_.back().get();
        const PadButton b = !modal && top && top->back_is_start() ? PadButton::Start : PadButton::Triangle;
        scripted.buttons |= u16(1u << unsigned(b)), scripted.pressure[size_t(b)] = 255;
    }
    {
        // The script's presses and held race controls reach the race's pad too (as an overlay on
        // player 1's: a pad plugged in still drives).
        for (int player = 0; player < 2; ++player) {
            gt3r::PadState ov = player ? press2_ : scripted;
            const ScriptedDrive& drive = player ? drive2_ : drive_;
            const auto hold = [&ov](PadButton b, float v) {
                if (v <= 0) return;
                ov.buttons |= u16(1u << unsigned(b));
                ov.pressure[size_t(b)] = std::max(ov.pressure[size_t(b)], u8(std::lround(v * 255)));
            };
            hold(PadButton::Cross, drive.gas), hold(PadButton::Square, drive.brake), hold(PadButton::Triangle, drive.reverse);
            hold(PadButton::Circle, drive.handbrake ? 1.0f : 0.0f);
            ov.set_axis(gt3r::PadAxis::LX, drive.sticks[0] != 0 ? drive.sticks[0] : drive.steer);
            ov.set_axis(gt3r::PadAxis::LY, drive.sticks[1]), ov.set_axis(gt3r::PadAxis::RX, drive.sticks[2]), ov.set_axis(gt3r::PadAxis::RY, drive.sticks[3]);
            for (unsigned b = 0; b < 16; ++b)
                if (drive.held & (1u << b)) ov.buttons |= u16(1u << b), ov.pressure[b] = 255;
            ov.connected = ov.buttons != 0 || drive.steer != 0 || drive.sticks[0] != 0 || drive.sticks[1] != 0 || drive.sticks[2] != 0 || drive.sticks[3] != 0;
            if (player == 0) menu_pad_ = ov;
            if (player == 0) touch_camera_ = touch_look_back_ = false, touch_look_.reset();
            if (player == 0 && !ov.connected && touch_ui_) { // (the on-screen controls when no script plays)
                ov = touch_.controls().pad();
                touch_camera_ = input::take_touch_camera(touch_.controls(), ov);
                touch_look_back_ = input::take_touch_look_back(touch_.controls(), ov);
                touch_look_ = input::take_touch_look(touch_.controls(), ov);
            }
            input_->set_overlay(player, ov);
        }
        for (unsigned b = 0; b < 16; ++b)
            if (drive_.held & (1u << b)) scripted.buttons |= u16(1u << b), scripted.pressure[b] = 255;
    }
#if GT3R_XR
    if (xr_) xr_input(dt);
#endif
    input_->update(dt);
    menu_dt_ = dt;
    if (was_waiting && !modal) pointer_.clear();
    pointer_actions_ = pointer_.take();
    if (!menu_pad_.connected) menu_pad_ = input_->menu_pad();
    const bool sticks = drive_.sticks[0] != 0 || drive_.sticks[1] != 0;
    {
        Screen* top = screens_.empty() ? nullptr : screens_.back().get();
        // The script's presses on top of the menu pad, not in its place: a control held by the script (gas=1) stays
        // down under a key pressed meanwhile, where dropping it for a frame made a press of its own afterwards.
        gt3r::PadState pad = top && top->menu_input_any_device() ? input_->any_device_pad() : input_->menu_pad();
        pad.buttons |= scripted.buttons;
        for (size_t b = 0; b < pad.pressure.size(); ++b) pad.pressure[b] = std::max(pad.pressure[b], scripted.pressure[b]);
        if (sticks) pad.set_axis(gt3r::PadAxis::LX, drive_.sticks[0]), pad.set_axis(gt3r::PadAxis::LY, drive_.sticks[1]);
        pad.connected = pad.connected || scripted.buttons != 0 || sticks;
        // The mouse's right button goes back on the app's own pages, as does a click or a tap on their "< Back".
        if (top && !top->follows_aspect())
            for (const gt3r::PointerInput::Action& a : pointer_actions_) {
                const bool on_back = a.kind == gt3r::PointerInput::Action::Kind::Click && on_back_button(a.x, a.y);
                if (a.kind == gt3r::PointerInput::Action::Kind::Back || on_back) pad.buttons |= u16(1u << unsigned(PadButton::Triangle)), pad.connected = true;
            }
        menu_.update(pad, dt);
    }
    const Uint64 update_start = SDL_GetTicksNS();
    {
        PROFILE_SCOPE("Update", "Update");
        if (modal) updates().dialog_update(*this);
        else if (Screen* top = screens_.empty() ? nullptr : screens_.back().get()) {
            const bool holds = (!scripted_ && !device_testing() && !benchmark_) || gt3r::ShaderWait::test_delay_ms() > 0;
            const bool held = gpu_ && shader_wait_.frame(holds && disc_, gpu_->warm_progress(), menu_, dt);
            if (!was_waiting && !held) top->update(*this, dt);
        }
    }
    const Uint64 update_end = SDL_GetTicksNS();
    apply_screen_changes();
    if (screens_.empty()) quit_ = true;

    follow_window();
    const auto elapsed = draw_clock_.advance(now, wall_ms / 1000.0, rates_);
    if (!elapsed) {
        gt3r::global_profiler().end_frame();
        return quit_ ? SDL_APP_SUCCESS : SDL_APP_CONTINUE;
    }
    race_left_out_ = unseen_pictures_.left_out(unseen_, now);
    wall_ms = *elapsed * 1000.0;
    if (fps_last_) ++fps_frames_, fps_time_ += double(now - fps_last_) / 1e9; // (a picture's frame: with the wait in it)
    fps_last_ = now;
    if (fps_time_ >= 0.5) fps_shown_ = fps_frames_ / fps_time_, fps_frames_ = 0, fps_time_ = 0;
    // The last frame's work on this thread, against three quarters of a frame at the rate the frames are shown: the rest is the
    // GPU's, the driver's threads' and the display's. (Not with a headset, which paces the frames, nor with no display.)
    {
        bool hinted = !run_.windowless;
#if GT3R_XR
        hinted = hinted && !xr_;
#endif
        const double rate = rates_.draw > 0 ? rates_.draw : refresh_rate();
        performance_hint_.frame(hinted && rate > 0 ? int64_t(0.75e9 / rate) : 0);
    }

    // Phones: the display's cutout and corners (asked again until the window has them, and when the safe area changes).
    if (gt3r::platform::is_mobile() && !display_insets_ && --insets_retry_ <= 0) {
        display_insets_ = gt3r::platform::query_display_insets();
        insets_retry_ = 30;
        if (display_insets_)
            LOG_INFO("Display cutout %d,%d,%d,%d px, corner radius %d px", display_insets_->left, display_insets_->top, display_insets_->right,
                     display_insets_->bottom, display_insets_->corner_radius);
    }
    const bool held = was_waiting || shader_wait_.active();
    const bool game = !held && !screens_.empty() && screens_.back()->follows_aspect();
#if GT3R_XR
    if (xr_) SDL_SetRenderTarget(renderer_, xr_->canvas()); // (the frame goes into the headset's canvas)
#endif
    const bool landscape = held || (!screens_.empty() && screens_.back()->landscape_ui());
    layout_ui(game, game && screens_.back()->view_fills_narrow(), landscape);
    // A controller can be active while the on-screen buttons are still visible.
    Ui::set_prompts(gt3r::button_prompts(*input_, ui_->touch() && touch_.controls().visible(), touch_ui_, ui_->menu_device()));
    const Uint64 render_start = SDL_GetTicksNS();
    std::optional<gt3r::ProfileScope> render_scope;
    render_scope.emplace("Render", "Render");
    begin_gamma_frame();
#ifdef __SWITCH__
    // On Switch Mesa 20.1, clearing FB0 before 3D work triggers a blocking nwindowDequeueBuffer
    // inside SDL_FlushRenderer before offscreen 3D passes start. Skip the redundant FB0 clear
    // when a full-screen 3D race overwrites 100% of FB0 with BLENDMODE_NONE.
    const bool skip_fb0_clear = !gamma_frame_ && game && video_.aspect == gt3r::platform::Aspect::Fill &&
                                !screens_.empty() && screens_.back()->view_fills_narrow();
    if (!skip_fb0_clear) ui_->clear();
#else
    ui_->clear();
#endif
    back_button_ = {}; // (the page draws it again: page_header)
    if (held) shader_wait_.render(*ui_);
    else if (!screens_.empty()) screens_.back()->render(*this, *ui_);
    if (!playing_campaign_) gt3r::ra::draw_notifications(achievements, *ui_);
    draw_parting();
    updates().dialog_render(*ui_); // (centered on whatever width the screen below laid out)
    if (touch_ui_) {
        touch_.set_safe_area(safe_area_window());
        touch_.render(*ui_);
    }
    draw_fps(!game);
#if GT3R_XR
    xr_draw_pointer();
#endif
    if (splash_active_) {
        // The picture fades out when the game is ready: it stays a moment, then goes over half
        // a second (the first screen is drawn under it, and the pictures keep it).
        const Uint64 now = SDL_GetTicksNS();
        if (!splash_until_) splash_until_ = now + kSplashHoldNs;
        float alpha = 255.0f;
        if (now > splash_until_) {
            const float gone = float(now - splash_until_) / float(kSplashFadeNs);
            alpha = 255.0f * (1.0f - std::min(gone, 1.0f));
            if (alpha <= 0.0f) splash_.release(), splash_active_ = false;
        }
        if (splash_active_) splash_.draw(renderer_, alpha);
    }
    // (GT4R_SHOT_GAMMA=1: the pictures as the window shows them, for checks)
    static const bool shot_gamma = SDL_getenv("GT4R_SHOT_GAMMA") != nullptr;
    if (gamma_frame_ && shot_gamma) gamma_pass_->end(video_.gamma), gamma_frame_ = false;
    ++frame_;
    if (!key_shot_.empty() && !shot_path_.empty()) {
        const size_t slash = shot_path_.find_last_of("/\\");
        save_screenshot((slash == std::string::npos ? std::string() : shot_path_.substr(0, slash + 1)) + key_shot_ + ".png");
        key_shot_.clear();
    }
    for (const std::string& p : pictures_) save_screenshot(p);
    pictures_.clear();
    if (recorder_) {
        recorder_->frame(renderer_, audio_ ? &audio_->voices() : nullptr);
        if (recorder_->failed() || (record_frames_ > 0 && recorder_->frames() >= record_frames_)) quit_ = true;
    }
    if (!stats_path_.empty()) write_stats(std::max(0.0, wall_ms - gpu_wait_ms_));
    if (selfcheck_on_) {
        selfcheck_.sample(*input_, wall_ms);
        if (selfcheck_.done()) {
            selfcheck_.finish(data_dir_);
            quit_ = true;
        }
    }
    if (!shot_frames_.empty()) {
        if (std::binary_search(shot_frames_.begin(), shot_frames_.end(), frame_)) {
            save_screenshot(shot_frame_path(shot_path_, frame_));
            if (frame_ == shot_frames_.back()) quit_ = true;
        }
    } else if (!shot_path_.empty() && frame_ >= shot_frame_) {
        save_screenshot(shot_path_);
        quit_ = true;
    }
    if (screenshot_wanted_) { // F12
        screenshot_wanted_ = false;
        const std::string dir = data_dir_ + "screenshots";
        SDL_CreateDirectory(dir.c_str());
        char stamp[40];
        const std::time_t t = std::time(nullptr);
        std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H.%M.%S", std::localtime(&t));
        std::string path = dir + "/GT4R " + stamp + ".png";
        for (int n = 2; gt3r::host_path_exists(path); ++n) path = dir + "/GT4R " + stamp + " (" + std::to_string(n) + ").png";
        save_screenshot(path);
    }
    if (gamma_frame_) gamma_pass_->end(video_.gamma); // (after the pictures: they keep the game's own colors)
    perf::DualControlProfiler::global().inject_render_work();
    const Uint64 render_end = SDL_GetTicksNS();
    render_scope.reset();
    const bool trace_race = race_logging_ && !held && !unpaced_ && !unjudged_frames_ &&
                            !screens_.empty() && screens_.back()->active_race();
    const Uint64 before_present = SDL_GetTicksNS();
    // (The device test's copy: its frames overlap as the game's, their GPU times from fences (GpuContext::time_frames); without
    // them (OpenGL ES) it reads each frame back before showing it, a phone's too, the wait the GPU's time.)
    const bool read_back = run_.windowless || (device_testing() && !(gpu_ && gpu_->timing_frames()));
    {
        PROFILE_SCOPE("Present", "Present");
        if (read_back) {
            // Nothing is presented: the display would hold the frames back (or, asleep, not give a picture to draw into). Reading a
            // pixel back instead has what the frame drew drawn and waits for it, so frames do not pile up. (The middle's: inside the
            // game's picture whatever its shape; a viewport without it has all of itself read.)
            int pw = 0, ph = 0;
            SDL_GetRenderOutputSize(renderer_, &pw, &ph);
            const SDL_Rect pixel{pw / 2, ph / 2, 1, 1};
            SDL_Surface* read = SDL_RenderReadPixels(renderer_, &pixel);
            SDL_DestroySurface(read ? read : SDL_RenderReadPixels(renderer_, nullptr));
            gpu_wait_ms_ = double(SDL_GetTicksNS() - before_present) / 1e6;
        }
        // (A picture without its race is not presented: the window keeps the last whole one.)
        const bool raceless = race_left_out_ && !screens_.empty() && screens_.back()->leaves_scene_out();
        if (!run_.windowless) {
            if (!raceless) SDL_RenderPresent(renderer_);
        } else if (gpu_) {
            free_unpresented_memory(*gpu_);
        }
        if (gpu_) gpu_->frame_presented(!race_logging_ || (trace_race && gpu_->timing_frames() && race_diagnostics_.sample(now)));
    }
    gt3r::global_profiler().end_frame();
    const double present_ms = double(SDL_GetTicksNS() - before_present) / 1e6;
    if (trace_race)
        race_diagnostics_.frame(gpu_.get(), wall_ms, double(before_present - now) / 1e6, present_ms,
                                thermal_monitor_, thermal_on_ ? &thermal_ : nullptr);
    if (device_testing()) {
        device_test_frame(double(before_present - now) / 1e6, gpu_wait_ms_);
        device_test_scale(wall_ms, double(SDL_GetTicksNS() - before_present) / 1e6);
    }
#if GT3R_XR
    if (xr_) xr_->end_frame(); // (the canvases to the headset)
#endif
    // A graphics driver that gave up never comes back, and the frames that never finish fill the memory: closed with a message.
    if (gpu_ && std::strstr(SDL_GetError(), "DEVICE_LOST")) {
        switch_gpu::poll_gpu_faults("device_lost");
        gt3r::flight_recorder::record("gpu", "device lost");
        LOG_ERROR("The graphics device was lost: %s", SDL_GetError());
        memory_log_.device_lost();
        gt3r::platform::log_recent_events();
        if (!scripted_) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kAppName, "The graphics driver stopped responding, so the game has to close.", window_);
        return SDL_APP_FAILURE;
    }
    // Automatic car detail first: a slow frame takes the added detail away before the resolution, and it grows before the
    // resolution does. One of them at a time judges the frames.
    // (Neither while a video export runs, its frames as slow as its renders make them (set_unpaced): the video has its own size,
    // its renders every car's nearest model; both carry on afterwards from where they were.)
    if (!screens_.empty() && screens_.back()->leaves_scene_out()) unjudged_frames_ = 2; // (this frame and the next, whose time runs from it)
    const bool judged = !unpaced_ && !benchmark_ && unjudged_frames_ == 0;
    if (!unpaced_ && !benchmark_ && unjudged_frames_ > 0) --unjudged_frames_;
    const size_t detail_was = detail_.budget();
    if (judged) detail_.frame(wall_ms);
    if (detail_.budget() != detail_was) LOG_INFO("Car detail: %zu triangles a picture (%.1f FPS)", detail_.budget(), fps_shown_);
    // (The menus hold it: their 3D is light, and their slow frames are loads and scripts a smaller picture would not help.)
    if (const double ms = detail_.for_resolution(wall_ms); dynamic_on_ && judged && ms >= 0 && !held && (screens_.empty() || !screens_.back()->holds_dynamic_resolution()))
        if (const float s = dynamic_.frame(ms, double(SDL_GetTicksNS() - before_present) / 1e6); s != gpu_->render_scale()) {
            LOG_INFO("Dynamic resolution: %d %%", int(std::lround(s * 100)));
            if (s > gpu_->render_scale()) detail_.resolution_went_up();
            gpu_->set_render_scale(s);
        }
    thermal_frame(wall_ms, judged);
    end_ticks_ = SDL_GetTicksNS();
    if (perf::DualControlProfiler::global().active()) {
        if (perf::DualControlProfiler::global().note_frame(double(render_end - render_start) / 1e6,
                                                           double(end_ticks_ - now) / 1e6)) {
#if GT3R_GLES
            if (gpu_ && gpu_->gles()) {
                const auto s = gt3r::render::gles::opt_stats();
                LOG_INFO("GLES(Vol30) stats: ubo_ring_hits=%llu ubo_orphans=%llu short_copies=%llu direct_presents=%llu skipped_self_copies=%llu",
                         (unsigned long long)s.ubo_ring_hits, (unsigned long long)s.ubo_orphans,
                         (unsigned long long)s.short_copies, (unsigned long long)s.direct_presents,
                         (unsigned long long)s.skipped_self_copies);
            }
#endif
        }
    }
    if ((frame_ % 60) == 0) switch_gpu::poll_gpu_faults("periodic");
    if (benchmark_) {
        benchmark_->note_frame(now, end_ticks_, double(end_ticks_ - now) / 1e6, double(update_end - update_start) / 1e6,
                               double(render_end - render_start) / 1e6, present_ms, gpu_ ? gpu_->render_scale() : 0.0f);
        if (benchmark_->check_timeout(end_ticks_)) quit_ = true;
    }
    if (double(end_ticks_ - before_present) / 1e6 > 250) {
        LOG_WARN("Frame %d: presenting took %.0f ms", frame_, double(end_ticks_ - before_present) / 1e6);
        switch_gpu::poll_gpu_faults("present_stall");
    }
    const gt3r::hitch::Phases phases{now, input_start, update_start, update_end, render_start, before_present};
    if (phases.slow()) LOG_WARN("%s", phases.warning(frame_, gt3r::hitch::work).c_str());
    memory_log_.frame(end_ticks_);
    if (quit_ && benchmark_ && !benchmark_->valid()) return SDL_APP_FAILURE; // (the result is still written: shutdown)
    return quit_ ? SDL_APP_SUCCESS : SDL_APP_CONTINUE;
}

bool App::screen_takes_touch(const SDL_Event& local) const {
    if (screens_.empty()) return false;
    if (local.type == SDL_EVENT_FINGER_DOWN && local.tfinger.touchID != SDL_MOUSE_TOUCHID) return screens_.back()->takes_touch(local.tfinger.x, local.tfinger.y);
    if (local.type == SDL_EVENT_MOUSE_BUTTON_DOWN && local.button.which == SDL_TOUCH_MOUSEID) return screens_.back()->takes_touch(local.button.x, local.button.y);
    return false;
}

SDL_AppResult App::event(const SDL_Event& e) {
    if (e.type == SDL_EVENT_QUIT) {
        if (!screens_.empty()) screens_.back()->on_quit(*this);
        return SDL_APP_SUCCESS;
    }
    // Android's back button: not a key of the controls (where it would be Triangle, a race's reverse too, held as long as the system
    // holds it), but one press of the button the top screen gives it (Screen::back_is_start), taken in iterate().
    if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && e.key.scancode == SDL_SCANCODE_AC_BACK) {
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
            // Capture owns input until the new binding is set or cancelled.
            // Keep system Back distinct from a bindable controller button.
            if (input_->capturing()) input_->cancel_capture();
            else back_pressed_ = true;
        }
        return SDL_APP_CONTINUE;
    }
    menu_devices_.event(e);
    input_->handle_event(e);
    // Back in front: the controllers' motors as they should be now (a stop sent while away can be lost).
    if (e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) input_->window_focus_gained();
    if (audio_ && (e.type == SDL_EVENT_AUDIO_DEVICE_ADDED || e.type == SDL_EVENT_AUDIO_DEVICE_REMOVED)) audio_->device_event(e);
    mouse_event(e);
    // macOS hands a join link (gt4r://join/<CODE>; the engine's net/join_link.h) to the game as a dropped file.
    if (e.type == SDL_EVENT_DROP_FILE && e.drop.data && gt3r::net::is_join_link(e.drop.data))
        gt3r::net::join_links().add(e.drop.data);
    else if (e.type == SDL_EVENT_DROP_FILE && e.drop.data && (screens_.empty() || !screens_.back()->takes_dropped_file(e.drop.data))) {
        const std::string path = e.drop.data;
        const bool zip = path.size() > 4 && gt3r::to_lower(path.substr(path.size() - 4)) == ".zip";
        if (!zip) request_disc(path);
        // (a mod for the open disc; over a game or a race being played only once that is left)
        else if (disc_ && !screens_.empty() && !screens_.back()->follows_aspect()) push_dropped_mod(path);
    }
    if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_F12 && !e.key.repeat) screenshot_wanted_ = true;
#if GT3R_XR
    if (xr_ && e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_F9 && !e.key.repeat) xr_->recenter(); // (Recenter view)
#endif
    if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_F11 && !e.key.repeat) {
        settings::Video v = video_;
        v.fullscreen = !fullscreen();
        video_.fullscreen = fullscreen();
        set_video(v);
    }
    // Full screen entered or left another way (macOS's green button, the window manager): kept too.
    if ((e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN || e.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) && !scripted_) {
        if (const bool on = e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN; video_.fullscreen != on) {
            settings::Video v = video_;
            v.fullscreen = on;
            set_video(v);
        }
    }
    // GT3Activity reports changes of refresh even when the surface stays the same. A resumed surface needs its own vote.
    if (e.type == SDL_EVENT_DID_ENTER_FOREGROUND && race_logging_) {
        thermal_resumed_ = true;
        apply_frame_limit();
    }
    if (e.type == SDL_EVENT_WINDOW_MINIMIZED || e.type == SDL_EVENT_WINDOW_HIDDEN) window_back_ = false;
    if (e.type == SDL_EVENT_WINDOW_RESTORED || e.type == SDL_EVENT_WINDOW_SHOWN || e.type == SDL_EVENT_WINDOW_MAXIMIZED || e.type == SDL_EVENT_WINDOW_FOCUS_GAINED)
        window_back_ = true;
    if (e.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED && race_logging_) thermal_start();
    if (e.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED || e.type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED) apply_frame_limit();
    if (e.type == SDL_EVENT_WINDOW_SAFE_AREA_CHANGED || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || e.type == SDL_EVENT_DID_ENTER_FOREGROUND)
        display_insets_.reset(), insets_retry_ = 0; // (asked again: a turn, a folding phone)
    if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || e.type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        gt3r::clear_packed_file_cache();
        reset_dynamic_scale();
    }
    // Songs copied in while the game was away (the Files app on phones), music access allowed or taken back meanwhile; no songs
    // measured while a phone's game is in the background.
    if (e.type == SDL_EVENT_DID_ENTER_FOREGROUND) follow_music_folder(true);
    // The device test's copy left for another app: the test is over (Android ends its activity, perhaps without a quit).
    if (e.type == SDL_EVENT_WILL_ENTER_BACKGROUND && device_runner_ && !device_runner_->done()) {
        device_runner_->stop();
        return SDL_APP_SUCCESS;
    }
    if (e.type == SDL_EVENT_WILL_ENTER_BACKGROUND) gt3r::flight_recorder::record("app", "background");
    else if (e.type == SDL_EVENT_DID_ENTER_FOREGROUND) gt3r::flight_recorder::record("app", "foreground");
    else if (e.type == SDL_EVENT_TERMINATING) gt3r::flight_recorder::record("app", "terminating");
    if (gt3r::platform::is_mobile() && (e.type == SDL_EVENT_WILL_ENTER_BACKGROUND || e.type == SDL_EVENT_DID_ENTER_FOREGROUND))
        music_.library().set_away(e.type == SDL_EVENT_WILL_ENTER_BACKGROUND);
    SDL_Event local = e; // the pointer in UI units
    SDL_ConvertEventToRenderCoordinates(renderer_, &local);
#if GT3R_XR
    if (xr_) mirror_pointer(local);
#endif
    static const std::vector<gt3r::UiRect> kNone;
    if (touch_ui_ && !screen_takes_touch(local) && touch_.event(local, ui_ ? ui_->touch_first() : kNone))
        return SDL_APP_CONTINUE; // a finger on the on-screen controls
    if (!scripted_) pointer_.event(local, ui_ && ui_->landscape()); // (a scripted run's mouse is its script's)
    screen_event(local);
    return SDL_APP_CONTINUE;
}

void App::screen_event(const SDL_Event& e) {
    if (updates().modal()) return;
    if (shader_wait_.active()) shader_wait_.on_event(e);
    else if (!screens_.empty()) screens_.back()->on_event(*this, e);
}

void App::save_screenshot(const std::string& path) {
    SDL_Surface* shot = SDL_RenderReadPixels(renderer_, nullptr);
    if (!shot) return;
    SDL_Surface* rgba = SDL_ConvertSurface(shot, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(shot);
    if (!rgba) return;
    std::vector<u32> px(size_t(rgba->w) * rgba->h);
    for (int y = 0; y < rgba->h; ++y)
        std::memcpy(&px[size_t(y) * rgba->w], static_cast<u8*>(rgba->pixels) + size_t(y) * rgba->pitch, size_t(rgba->w) * 4);
#ifdef __SWITCH__
    // When FB0 clear is skipped on Switch, kColourOnly preserves FB0's uninitialized alpha;
    // window screenshots are always opaque.
    for (u32& c : px) c |= 0xFF000000u;
#endif
    const Bytes png = gt3r::encode_png(u32(rgba->w), u32(rgba->h), px);
    SDL_DestroySurface(rgba);
    if (gt3r::write_host_file(path, png)) LOG_INFO("Screenshot saved: %s", path.c_str());
#if GT3R_XR
    save_eyes(path);
#endif
}

// --stats: a line a second (60 frames): the frame, the seconds since launch, the frames' mean
// and longest work in ms, the process's resident memory in MB; a run without a window adds the frames' mean wait for the GPU in
// ms, which its work is without (with a window the work has the presenting, whose wait for the display it is when nothing paces
// the frames).
void App::write_stats(double frame_ms) {
    if (frame_ > 1) stats_ms_ += frame_ms, stats_wait_ms_ += gpu_wait_ms_, stats_max_ = std::max(stats_max_, frame_ms), ++stats_frames_;
    if (frame_ % 60 != 0 || !stats_frames_) return;
    if (std::FILE* f = std::fopen(stats_path_.c_str(), "a")) {
        std::fprintf(f, "%d %.1f %.2f %.2f %.1f", frame_, double(SDL_GetTicksNS() - start_ticks_) / 1e9, stats_ms_ / stats_frames_, stats_max_, resident_mb());
        if (run_.windowless) std::fprintf(f, " %.2f", stats_wait_ms_ / stats_frames_);
        std::fprintf(f, "\n");
        std::fclose(f);
    }
    stats_ms_ = stats_max_ = stats_wait_ms_ = 0, stats_frames_ = 0;
}

void App::shutdown() {
    gt3r::flight_recorder::record("app", "shutdown");
    switch_gpu::poll_gpu_faults("shutdown");
#if GT3R_GLES
    if (gpu_ && gpu_->gles()) {
        const auto s = gt3r::render::gles::opt_stats();
        LOG_INFO("GLES(Vol30) stats: ubo_ring_hits=%llu ubo_orphans=%llu short_copies=%llu direct_presents=%llu skipped_self_copies=%llu",
                 (unsigned long long)s.ubo_ring_hits, (unsigned long long)s.ubo_orphans,
                 (unsigned long long)s.short_copies, (unsigned long long)s.direct_presents,
                 (unsigned long long)s.skipped_self_copies);
    }
#endif
    switch_gpu::log_startup_summary();
    if (benchmark_ && !benchmark_->write_result(*this)) LOG_ERROR("Benchmark: could not write %s", benchmark_->config().output_path.c_str());
    if (profile_report_on_exit_ && gt3r::global_profiler().frame_count() > 0)
        LOG_INFO("\n%s", gt3r::global_profiler().format_report().c_str());
    achievements.shutdown();
    discord_status().shutdown(); // clears the Discord status
    // The device test's copy ended before its result (the player closed it): a stop, not a failure.
    if (device_runner_ && !device_runner_->done()) device_runner_->stop();
    recorder_.reset(); // (the video and its sound closed)
    // Screens stop their streams before the audio and the disc go, the top one first: a race reads the menus below it.
    gt3r::clear_screens(pending_);
    gt3r::clear_screens(screens_);
    course_ahead_.forget();
    music_.library().cancel(); // (a scan's and the measuring's threads)
    forget_disc_music();
    sound_.reset();
    audio_.reset();
    db_.reset();
    gt3r::texture_pack::set_pack(nullptr);
    gt3r::ui_font::set_borrowed_font({});
    vfs_.reset();
    disc_.reset();
    if (parting_) SDL_DestroyTexture(parting_), parting_ = nullptr;
    gamma_pass_.reset();
    ui_.reset();
    splash_.release(); // (its picture belongs to the renderer, which goes with it below)
    input_.reset();
    if (dialog_mutex_) SDL_DestroyMutex(dialog_mutex_);
#if GT3R_XR
    xr_.reset(); // (its canvases and swapchains before the renderer and the device)
#endif
    if (gpu_) gpu_.reset(); // (its renderer goes with it)
    else if (renderer_) SDL_DestroyRenderer(renderer_);
    if (window_) SDL_DestroyWindow(window_);
    window_ = nullptr;
    gt3r::log_file::close();
#if defined(SDL_PLATFORM_SWITCH)
    if (!gt3r::unified_switch_platform_active()) {
        if (switch_dlc2_mounted_) {
            romfsUnmount("dlc2");
            switch_dlc2_mounted_ = false;
        }
        if (switch_dlc1_mounted_) {
            romfsUnmount("dlc1");
            switch_dlc1_mounted_ = false;
        }
        if (switch_apm_inited_) {
            apmExit();
            switch_apm_inited_ = false;
        }
    }
#endif
    if (gt3r::engine_handoff_in_progress()) {
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD | SDL_INIT_JOYSTICK | SDL_INIT_SENSOR);
    } else {
        SDL_Quit();
    }
}

void App::fade_out_picture(SDL_Texture* picture, float seconds) {
    if (parting_) SDL_DestroyTexture(parting_);
    parting_ = picture, parting_seconds_ = parting_left_ = std::max(seconds, 1e-3f), parting_ticks_ = 0;
}

void App::draw_parting() {
    if (!parting_) return;
    // Its time from the first drawing, a frame's step at most a 30th of a second (the race's first pictures may be long ones:
    // the fade is seen whole).
    const Uint64 now = SDL_GetTicksNS();
    if (parting_ticks_) parting_left_ -= std::min(float(double(now - parting_ticks_) / 1e9), 1.0f / 30);
    parting_ticks_ = now;
    if (parting_left_ <= 0) {
        SDL_DestroyTexture(parting_), parting_ = nullptr;
        return;
    }
    const float scale = float(Ui::kHeight) / 480.0f;
    const float ph = 480 * scale;
    const float pw = parting_->h > 0 ? ph * float(parting_->w) / float(parting_->h) : 640 * scale;
    const float x = (ui_->width() - pw) / 2;
    const float a = std::clamp(parting_left_ / parting_seconds_, 0.0f, 1.0f);
    const SDL_FRect whole{x, 0, pw, ph};
    // The menus' 4:3 page had black beside it: a wider screen's sides (16:9, filled) fade the same way, the race's picture
    // behind them not seen before the page's.
    if (x > 0.5f) {
        const SDL_FRect sides[2] = {{0, 0, x, ph}, {x + pw, 0, ui_->width() - (x + pw), ph}};
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 0, 0, 0, u8(a * 255));
        SDL_RenderFillRects(renderer_, sides, 2);
    }
    SDL_SetTextureBlendMode(parting_, SDL_BLENDMODE_BLEND);
    SDL_SetTextureAlphaModFloat(parting_, a);
    SDL_RenderTexture(renderer_, parting_, nullptr, &whole);
}

} // namespace gt4r
