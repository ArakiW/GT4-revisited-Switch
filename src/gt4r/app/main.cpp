// Unified entry point using SDL3's callback model.
// Runs both GT4 Revisited (Gran Turismo 4, Spec II, GT4 Prologue, Tourist Trophy) and
// GT3 Revisited (Gran Turismo 3: A-Spec, Gran Turismo Concept) in a single binary with
// automatic disc-engine detection and zero-leak in-process hot-switching.

#define SDL_MAIN_USE_CALLBACKS 1
#include "app/app.h"
#include "app/gles_probe.h"
#include "base/app_identity.h"
#include "base/build_info.h"
#include "base/config.h"
#include "base/engine_handoff.h"
#include "base/file.h"
#include "base/log.h"
#include "base/log_file.h"
#include "gt3r_version.h"
#include "gt4r/app/app.h"
#include "gt4r/app/app_identity.h"
#include "gt4r_version.h"
#include "net/join_link.h"
#include "platform/recent_discs.h"

#include <SDL3/SDL_main.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#if defined(SDL_PLATFORM_SWITCH)
#include <switch.h>
#endif

namespace {

void to_console() {
#ifdef _WIN32
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* f = nullptr;
        freopen_s(&f, "CONOUT$", "w", stdout);
    }
#endif
}

void set_process_env(const char* name, const std::string& val) {
    if (val.empty()) {
        SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), name);
#ifdef _WIN32
        _putenv_s(name, "");
#else
        unsetenv(name);
#endif
    } else {
        SDL_SetEnvironmentVariable(SDL_GetEnvironment(), name, val.c_str(), true);
#ifdef _WIN32
        _putenv_s(name, val.c_str());
#else
        setenv(name, val.c_str(), 1);
#endif
    }
}

#if defined(SDL_PLATFORM_SWITCH)
constexpr u64 kSwitchBaseProgramId = 0x0100673400048000ULL;
constexpr u64 kSwitchAocBaseId     = 0x0100673400049000ULL;
constexpr u64 kSwitchDlcIds[4] = {
    0x0100673400049001ULL, // DLC1: GT4 DataPack (pool.02, pool.03)
    0x0100673400049002ULL, // DLC2: Optional HD Track Textures (mods/)
    0x0100673400049003ULL, // DLC3: Optional Tourist Trophy Disc Pack (discs/ / mods/)
    0x0100673400049004ULL, // DLC4: Optional GT3 A-Spec / Concept Disc Pack (discs/ / mods/)
};
constexpr const char* kSwitchDlcMounts[4] = {"dlc1", "dlc2", "dlc3", "dlc4"};
bool g_switch_apm_inited = false;

struct SwitchAocDiscovery {
    bool aoc_queried = false;
    u64 base_id = kSwitchAocBaseId;
    bool installed[5] = {}; // 1-indexed slots 1..4
};

SwitchAocDiscovery query_installed_switch_dlcs() {
    SwitchAocDiscovery out;
    // Query Horizon OS AddOnContent manager ("aoc:u") BEFORE calling romfsMountFromDataArchive.
    // On Ryujinx, calling fsOpenDataStorageByDataId on an uninstalled DLC title ID throws an
    // unhandled FileNotFoundException; querying aoc:u first ensures we ONLY mount installed DLCs.
    Service aoc_srv{};
    if (R_FAILED(smGetService(&aoc_srv, "aoc:u"))) {
        return out;
    }

    // Cmd 5: GetAddOnContentBaseId(u64 pid_placeholder, pid) -> u64 base_id
    {
        u64 in_pid_placeholder = 0;
        u64 base_id = 0;
        SfDispatchParams disp{};
        disp.in_send_pid = true;
        if (R_SUCCEEDED(serviceDispatchImpl(&aoc_srv, 5, &in_pid_placeholder, sizeof(in_pid_placeholder),
                                            &base_id, sizeof(base_id), disp)) &&
            base_id != 0) {
            out.base_id = base_id;
            if (base_id != kSwitchAocBaseId) {
                // Running as a bare .nro under a donor game (Title Takeover): ignore donor DLCs.
                serviceClose(&aoc_srv);
                out.aoc_queried = true;
                return out;
            }
        }
    }

    // Cmd 2: CountAddOnContent(u64 pid_placeholder, pid) -> u32 count
    u32 total_count = 0;
    {
        u64 in_pid_placeholder = 0;
        SfDispatchParams disp{};
        disp.in_send_pid = true;
        if (R_SUCCEEDED(serviceDispatchImpl(&aoc_srv, 2, &in_pid_placeholder, sizeof(in_pid_placeholder),
                                            &total_count, sizeof(total_count), disp))) {
            out.aoc_queried = true;
        }
    }

    // Cmd 3: ListAddOnContent(u32 offset, u32 count, u64 pid_placeholder, pid) -> (u32 returned, buffer<u32, 6>)
    if (out.aoc_queried && total_count > 0) {
        u32 indices[32] = {};
        const u32 req_count = total_count < 32u ? total_count : 32u;
        struct {
            u32 offset;
            u32 count;
            u64 pid_placeholder;
        } in{0, req_count, 0};
        u32 returned = 0;
        SfDispatchParams disp{};
        disp.in_send_pid = true;
        disp.buffer_attrs.attr0 = SfBufferAttr_HipcMapAlias | SfBufferAttr_Out;
        disp.buffers[0] = {indices, sizeof(indices)};
        if (R_SUCCEEDED(serviceDispatchImpl(&aoc_srv, 3, &in, sizeof(in), &returned, sizeof(returned), disp))) {
            const u32 n = returned < 32u ? returned : 32u;
            for (u32 i = 0; i < n; ++i) {
                const u32 idx = indices[i];
                if (idx >= 1u && idx <= 4u) out.installed[idx] = true;
            }
        }
    }

    serviceClose(&aoc_srv);
    return out;
}

bool mount_switch_dlc_once(u64 dlc_id, const char* mount_name) {
    // Concrete storage IDs valid across real Horizon OS (Switch SD/NAND), Ryujinx, and Citron.
    // NEVER pass None(0)/Any(6) (Ryujinx KeyNotFoundException) or GameCard(2) (Citron assertion).
    const NcmStorageId storages[] = {
        NcmStorageId_SdCard,
        NcmStorageId_BuiltInUser,
    };
    for (NcmStorageId st : storages) {
        if (R_SUCCEEDED(romfsMountFromDataArchive(dlc_id, st, mount_name))) return true;
    }
    return false;
}

void switch_platform_init_once() {
    if (gt3r::unified_switch_platform_active()) return;
    fsdevMountSdmc();
    u64 prog_id = 0;
    svcGetInfo(&prog_id, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0);
    // Only treat the process as our installed NSP when ProgramId matches kSwitchBaseProgramId.
    // Ryujinx's direct .nro loader reports envIsNso()==true under SystemApplet 010000000000100d
    // with no process RomFS, where romfsInit() crashes Fs with KeyNotFoundException.
    const bool is_gt4r_nsp = (prog_id == kSwitchBaseProgramId);
    if (is_gt4r_nsp) romfsInit();
    socketInitializeDefault();
    if (R_SUCCEEDED(apmInitialize())) {
        g_switch_apm_inited = true;
        appletSetCpuBoostMode(ApmCpuBoostMode_Normal);
        apmSetPerformanceConfiguration(ApmPerformanceMode_Normal, 0x92220007u); // 1020 CPU / 460.8 GPU handheld
        apmSetPerformanceConfiguration(ApmPerformanceMode_Boost, 0x00020004u);  // 1020 CPU / 768 GPU docked
    }
    if (is_gt4r_nsp) {
        const SwitchAocDiscovery aoc = query_installed_switch_dlcs();
        if (aoc.aoc_queried) {
            for (int i = 0; i < 4; ++i) {
                const bool ok = aoc.installed[i + 1] &&
                                mount_switch_dlc_once(aoc.base_id + u64(i + 1), kSwitchDlcMounts[i]);
                gt3r::set_switch_dlc_mounted(i + 1, ok);
            }
        } else {
            // Fallback only if aoc:u is completely unavailable: mount required DLC1 if split pool needs it.
            if (gt3r::host_path_exists("romfs:/discs/pool.00") && !gt3r::host_path_exists("romfs:/discs/pool.02")) {
                gt3r::set_switch_dlc_mounted(1, mount_switch_dlc_once(kSwitchDlcIds[0], kSwitchDlcMounts[0]));
            }
        }
    }
    if (const auto cfg = gt3r::IniDocument::load("sdmc:/switch/gt4r/config.ini")) {
        if (const auto v = cfg->get("switch", "invert_y"); v && *v != "0")
            set_process_env("GT4R_SWITCH_INVERT_Y", "1");
    }
    gt3r::set_unified_switch_platform_active(true);
}

void switch_platform_exit_once() {
    if (!gt3r::unified_switch_platform_active()) return;
    for (int i = 3; i >= 0; --i) {
        if (gt3r::switch_dlc_mounted(i + 1)) {
            romfsUnmount(kSwitchDlcMounts[i]);
            gt3r::set_switch_dlc_mounted(i + 1, false);
        }
    }
    if (g_switch_apm_inited) {
        apmExit();
        g_switch_apm_inited = false;
    }
    gt3r::set_unified_switch_platform_active(false);
}
#endif

// Extracts the first positional disc image argument (ignoring option values).
std::string find_positional_disc_arg(int argc, char** argv) {
    for (int i = 1; i < argc && argv; ++i) {
        if (!argv[i] || !argv[i][0]) continue;
        const std::string_view a(argv[i]);
        if (a == "--join" || a == "--browse" || a == "--shot" || a == "--screen" || a == "--shot-frame" ||
            a == "--record" || a == "--record-frames" || a == "--stats" || a == "--sweep" || a == "--sweep-out" ||
            a == "--pace" || a == "--benchmark" || a == "--benchmark-out" || a == "--benchmark-warmup" ||
            a == "--benchmark-timeout" || a == "--benchmark-settings" || a == "--benchmark-music" ||
            a == "--msaa" || a == "--render-scale" || a == "--device-test" || a == "--device-test-size" ||
            a == "--device-test-at" || a == "--env" || a == "--keys" || a == "--probe-3d") {
            ++i;
            continue;
        }
        if (a[0] == '-') continue;
        if (a.rfind("gt4r://", 0) == 0 || a.rfind("gt3r://", 0) == 0) continue;
        return std::string(a);
    }
    return {};
}

struct UnifiedHost {
    enum class Active { None, Gt4, Gt3 };
    Active active = Active::None;
    std::unique_ptr<gt4r::App> gt4;
    std::unique_ptr<gt3r::App> gt3;
    std::string prog_name = "gt4r";
    std::string root_dir;
    std::string gt3_dir;
    std::string orig_gt3r_data_dir;

    void remember_disc_in_root_config(const std::string& disc_path) const {
        if (root_dir.empty() || disc_path.empty()) return;
        const std::string cfg_path = root_dir + "config.ini";
        gt3r::IniDocument cfg;
        if (auto loaded = gt3r::IniDocument::load(cfg_path)) cfg = std::move(*loaded);
        std::vector<std::string> recent = gt3r::platform::load_recent_discs(cfg);
        cfg.set("game", "disc", disc_path);
        gt3r::platform::save_recent_discs(cfg, gt3r::platform::push_recent_disc(std::move(recent), disc_path));
        cfg.save(cfg_path);
    }

    bool start_gt4(int argc, char** argv) {
        gt3r::net::set_join_link_config({"gt4r", 47628});
#if defined(SDL_PLATFORM_SWITCH)
        set_process_env("GT3R_DATA_DIR", root_dir);
#else
        set_process_env("GT3R_DATA_DIR", orig_gt3r_data_dir);
#endif
        gt4r::name_the_engine();
        gt4 = std::make_unique<gt4r::App>();
        if (!gt4->init(argc, argv)) {
            gt4->shutdown();
            gt4.reset();
            active = Active::None;
            return false;
        }
        active = Active::Gt4;
        return true;
    }

    bool start_gt3(int argc, char** argv) {
        gt3r::net::set_join_link_config({"gt3r", 47629});
        gt3r::host_make_dir(gt3_dir);
        set_process_env("GT3R_DATA_DIR", gt3_dir);
        gt3r::set_app_identity({"GT3 Revisited", GT3R_VERSION, "gt3r"});
        gt3 = std::make_unique<gt3r::App>();
        if (!gt3->init(argc, argv)) {
            gt3->shutdown();
            gt3.reset();
            active = Active::None;
            return false;
        }
        active = Active::Gt3;
        return true;
    }

    void teardown_active(bool for_handoff) {
        gt3r::set_engine_handoff_in_progress(for_handoff);
        if (gt4) {
            gt4->shutdown();
            gt4.reset();
        }
        if (gt3) {
            gt3->shutdown();
            gt3.reset();
        }
        active = Active::None;
        gt3r::set_engine_handoff_in_progress(false);
    }

    bool perform_handoff(const gt3r::EngineHandoff& req) {
        if (req.target == gt3r::DiscEngine::Unknown) return true;
        remember_disc_in_root_config(req.disc_path);
        teardown_active(true);

        std::vector<std::string> args = {prog_name};
        if (!req.disc_path.empty()) args.push_back(req.disc_path);
        std::vector<char*> ptrs;
        ptrs.reserve(args.size() + 1);
        for (std::string& s : args) ptrs.push_back(s.data());
        ptrs.push_back(nullptr);

        const bool ok = (req.target == gt3r::DiscEngine::Gt3)
                            ? start_gt3(int(args.size()), ptrs.data())
                            : start_gt4(int(args.size()), ptrs.data());
        if (ok) return true;

        // Fallback cleanly to GT4R hub/setup if the target engine failed to start.
        std::vector<std::string> fb = {prog_name};
        char* fb_ptrs[2] = {fb[0].data(), nullptr};
        return start_gt4(1, fb_ptrs);
    }

    bool init(int argc, char** argv) {
        if (argc > 0 && argv && argv[0] && argv[0][0]) prog_name = argv[0];
        if (const char* env_dir = SDL_getenv("GT3R_DATA_DIR"); env_dir && *env_dir) orig_gt3r_data_dir = env_dir;
#if defined(SDL_PLATFORM_SWITCH)
        switch_platform_init_once();
        root_dir = "sdmc:/switch/gt4r/";
#else
        root_dir = gt4r::user_data_dir();
#endif
        if (!root_dir.empty() && root_dir.back() != '/' && root_dir.back() != '\\') root_dir += '/';
        gt3_dir = root_dir + "gt3/";
        gt3r::set_unified_disc_root(root_dir);

        // Decide which engine owns the initial disc before creating the first window.
        std::string initial_disc = find_positional_disc_arg(argc, argv);
        if (initial_disc.empty()) {
            if (const auto cfg = gt3r::IniDocument::load(root_dir + "config.ini"))
                initial_disc = cfg->get("game", "disc").value_or("");
        }
        const gt3r::DiscEngine engine = gt3r::probe_disc_engine(initial_disc);
        if (engine == gt3r::DiscEngine::Gt3) {
            // If initial_disc came from root config (not argv), pass it explicitly so GT3 opens it directly.
            if (find_positional_disc_arg(argc, argv).empty() && !initial_disc.empty()) {
                std::vector<std::string> args;
                args.reserve(size_t(argc) + 1);
                for (int i = 0; i < argc && argv; ++i)
                    if (argv[i]) args.emplace_back(argv[i]);
                if (args.empty()) args.push_back(prog_name);
                args.push_back(initial_disc);
                std::vector<char*> ptrs;
                ptrs.reserve(args.size() + 1);
                for (std::string& s : args) ptrs.push_back(s.data());
                ptrs.push_back(nullptr);
                if (start_gt3(int(args.size()), ptrs.data())) return true;
            } else {
                if (start_gt3(argc, argv)) return true;
            }
        }
        return start_gt4(argc, argv);
    }

    SDL_AppResult iterate() {
        if (gt3r::engine_handoff_pending()) {
            if (!perform_handoff(gt3r::take_engine_handoff())) return SDL_APP_FAILURE;
            return SDL_APP_CONTINUE;
        }
        SDL_AppResult r = SDL_APP_FAILURE;
        if (active == Active::Gt4 && gt4) r = gt4->iterate();
        else if (active == Active::Gt3 && gt3) r = gt3->iterate();
        if (r == SDL_APP_CONTINUE && gt3r::engine_handoff_pending()) {
            if (!perform_handoff(gt3r::take_engine_handoff())) return SDL_APP_FAILURE;
        }
        return r;
    }

    SDL_AppResult event(const SDL_Event& e) {
#if defined(SDL_PLATFORM_SWITCH)
        if (e.type == SDL_EVENT_DID_ENTER_FOREGROUND && g_switch_apm_inited) {
            appletSetCpuBoostMode(ApmCpuBoostMode_Normal);
            apmSetPerformanceConfiguration(ApmPerformanceMode_Normal, 0x92220007u);
            apmSetPerformanceConfiguration(ApmPerformanceMode_Boost, 0x00020004u);
        }
#endif
        if (active == Active::Gt4 && gt4) return gt4->event(e);
        if (active == Active::Gt3 && gt3) return gt3->event(e);
        return SDL_APP_CONTINUE;
    }

    void shutdown() {
        teardown_active(false);
        gt3r::log_file::close();
#if defined(SDL_PLATFORM_SWITCH)
        switch_platform_exit_once();
#endif
    }
};

} // namespace

SDL_AppResult SDL_AppInit(void** state, int argc, char** argv) {
    if (std::optional<bool> opens = gt3r::run_gles_probe(argc, argv))
        return *opens ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
    gt3r::net::set_join_link_config({"gt4r", 47628});
    for (int i = 1; i < argc && argv; ++i)
        if (argv[i] && !std::strcmp(argv[i], "--version")) {
            to_console();
            gt4r::name_the_engine();
            std::fputs(gt3r::build_info_text().c_str(), stdout);
            std::fflush(stdout);
            return SDL_APP_SUCCESS;
        }
    for (int i = 1; i < argc && argv; ++i)
        if (argv[i] && (!std::strcmp(argv[i], "--help") || !std::strcmp(argv[i], "-h"))) {
            to_console();
            std::printf("GT4 Revisited %s (Unified GT4 / Tourist Trophy / GT3 A-Spec / GT Concept)\n\n", GT4R_VERSION);
            std::printf("usage: gt4r [disc.iso|disc.chd|disc.gt4d] [options]\n\n"
                        "With a disc and no other choice the game starts from power on; Select on the\n"
                        "title or Gran Turismo mode's map (or their GT4R menu button) leaves it for the\n"
                        "home screen ([game] start = hub in config.ini: the home screen first).\n\n"
                        "  --browse <path>     open the asset browser on a file of the disc\n"
                        "  --screen <name>     open game, hub, settings, controls, cars, courses, menus, race or\n"
                        "                      cameraeditor (GT4R_CAMERA_EDITOR=<id>: that camera) at start\n"
                        "  --host              start in Online battle hosting a session; its code is printed\n"
                        "                      (\"Session code: ABCD-EFGH\"; hosted by address when no relay\n"
                        "                      server is set)\n"
                        "  --join <code>       start in Online battle joining the session with this code\n"
                        "  gt4r://join/<code>  the same, as a link (?server=<relay>: through that relay server)\n"
                        "  --shot <out.png>    save the requested picture(s), then quit\n"
                        "  --shot-frame <n>    which frame --shot saves (default 30); with --shot a frame\n"
                        "                      is a 60th of a second, held to that pace (--fast: not held;\n"
                        "                      the menus' movies then run behind)\n"
                        "  --shot-frames <list>  with --shot, save frames such as 30,90,120 as\n"
                        "                      <out>-<frame>.png and quit on the last one\n"
                        "  --keys <list>       scripted presses, e.g. \"down,down,cross,wait60,right\"\n"
                        "                      (\"select+start\": two together;\n"
                        "                      \"shot:<name>\": a picture <name>.png beside --shot's;\n"
                        "                      \"gas=1\", \"brake=0.5\", \"steer=-0.3\", \"reverse=1\",\n"
                        "                      \"handbrake=1\" hold a race control until changed,\n"
                        "                      \"release\" lets all go; \"quit\" ends the run;\n"
                        "                      \"click:<x>:<y>\", \"move:\", \"back:\" (the right button),\n"
                        "                      \"mousedown:<x>:<y>\", \"mouseup:<x>:<y>\",\n"
                        "                      \"wheel:<turns>:<x>:<y>\", \"drag:<x>:<y>:<x>:<y>\": the mouse,\n"
                        "                      in the page's 640 x 360 units; \"drop:<file>\"; \"f12\";\n"
                        "                      \"type:<text>\": text typed on a keyboard (\"typefile:<file>\":\n"
                        "                      the file's text, read when the key comes);\n"
                        "                      \"enter\": the Enter key;\n"
                        "                      \"@<file>\": the keys from a file, '#' comments)\n"
                        "  --record <out.mkv>  a video of the run through ffmpeg, a 60th of a second a\n"
                        "                      frame, the sound effects in <out>.sfx.wav, no music\n"
                        "                      (--record-frames <n>: so many frames, then quit)\n"
                        "  --stats <file>      a line a second: frame, seconds, mean and longest\n"
                        "                      frame work (ms), resident memory (MB)\n"
                        "  --sweep <list>      run the races of a list one after another, pictures of\n"
                        "                      each (screen_sweep.cpp); --sweep-out <dir>: where\n"
                        "  --visible           a scripted run (--shot, --keys, --sweep, --stats, GT4R_RACE,\n"
                        "                      GT4R_MENU, GT4R_VIEWER) with its window; without it nothing\n"
                        "                      is shown or heard and no real input read (GT4R_VISIBLE=1)\n"
                        "  --headless          any run without a window (GT4R_HEADLESS=1)\n"
                        "  --pace <n>          frames a second of a run without a window that goes by\n"
                        "                      the clock (default 60; display: its rate; off: not held)\n"
                        "  --benchmark <file>  benchmark a host GT4RRPL2 replay deterministically, writing JSON\n"
                        "                      to --benchmark-out <file> (--benchmark-warmup <n>,\n"
                        "                      --benchmark-timeout <s>, --benchmark-settings canonical|inherit,\n"
                        "                      --benchmark-music fixed|off|inherit, --msaa <n>, --render-scale <x>,\n"
                        "                      --gles, --gles-driver)\n"
                        "  --no-gpu            2D screens only\n"
                        "  GT4R_PROFILE=1      log a hierarchical frame profiler report on exit\n"
                        "  --version           the version and what it was built from, then quit\n");
            return SDL_APP_SUCCESS;
        }
    for (int i = 1; i < argc && argv; ++i)
        if (argv[i] && gt3r::net::is_join_link(argv[i]) && gt3r::net::hand_over_join_link(argv[i])) return SDL_APP_SUCCESS;
    auto* host = new UnifiedHost();
    *state = host;
    return host->init(argc, argv) ? SDL_APP_CONTINUE : SDL_APP_FAILURE;
}

SDL_AppResult SDL_AppIterate(void* state) { return static_cast<UnifiedHost*>(state)->iterate(); }

SDL_AppResult SDL_AppEvent(void* state, SDL_Event* event) { return static_cast<UnifiedHost*>(state)->event(*event); }

void SDL_AppQuit(void* state, SDL_AppResult) {
    if (auto* host = static_cast<UnifiedHost*>(state)) {
        host->shutdown();
        delete host;
    }
}
