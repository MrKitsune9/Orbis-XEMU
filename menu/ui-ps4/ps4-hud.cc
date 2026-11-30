/*
 * xemu-ps4: what is drawn over the emulated picture (ImGui): notifications and error messages
 * (xemu-notifications.h, which the desktop's xui implements), the frame rate, what is missing
 * before a game can start, and the settings / quick menu (L3+R3, or Options in the library: games,
 * reset, picture, audio, CPU layout, quit), in the look of ps4-theme.h.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include "ps4-frontend.h"
#include "ps4-settings.h"
#include "ps4-theme.h"
#include "ui/xemu-notifications.h"
#include "ui/xemu-settings.h"
#include "hw/xbox/nv2a/debug.h"

#include "imgui.h"

#include <algorithm>
#include <chrono>
#include <deque>
#include <dirent.h>
#include <mutex>
#include <string>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include <orbis/Pad.h>

extern "C" unsigned ps4_kit_cpu_mhz(void);

namespace
{
using Clock = std::chrono::steady_clock;

// --- notifications ---------------------------------------------------------------------------

struct Message
{
    std::string text;
    bool error;
    Clock::time_point shown;
};

std::mutex sMutex;
std::deque<Message> sQueue;     // waiting to be shown, oldest first
Message sCurrent;
bool sShowing;
constexpr auto kShowTime = std::chrono::seconds(4);
constexpr auto kErrorShowTime = std::chrono::seconds(10);

void Queue(const char *msg, bool error)
{
    std::lock_guard<std::mutex> lock(sMutex);
    sQueue.push_back({ msg, error, {} });
}

void DrawNotification()
{
    std::lock_guard<std::mutex> lock(sMutex);
    const auto now = Clock::now();
    if (sShowing && now - sCurrent.shown > (sCurrent.error ? kErrorShowTime : kShowTime)) {
        sShowing = false;
    }
    if (!sShowing && !sQueue.empty()) {
        sCurrent = sQueue.front();
        sCurrent.shown = now;
        sQueue.pop_front();
        sShowing = true;
    }
    if (!sShowing) {
        return;
    }
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(screen.x * 0.5f, screen.y - 80.0f), ImGuiCond_Always,
                            ImVec2(0.5f, 1.0f));
    ImGui::SetNextWindowBgAlpha(0.8f);
    ImGui::Begin("##notification", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing |
                     ImGuiWindowFlags_NoInputs);
    if (sCurrent.error) {
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", sCurrent.text.c_str());
    } else {
        ImGui::TextUnformatted(sCurrent.text.c_str());
    }
    ImGui::End();
}

// --- frame rate ------------------------------------------------------------------------------

// Top left: the game's frame rate (NV2A flips), the display's, and (Show load) GPU and threads
void DrawPerformance()
{
    static Clock::time_point last = Clock::now();
    static unsigned lastFlips;
    static uint64_t lastFrames;
    static float gameFps, displayFps;
    const auto now = Clock::now();
    const float secs = std::chrono::duration<float>(now - last).count();
    if (secs >= 0.5f) {
        uint64_t frames, displayFrames;
        ps4_present_stats(&frames, &displayFrames);
        const unsigned flips = g_nv2a_stats.frame_count;
        gameFps = (flips - lastFlips) / secs;
        displayFps = (frames - lastFrames) / secs;
        lastFlips = flips;
        lastFrames = frames;
        last = now;
    }
    if (!ps4_settings.show_fps && !ps4_pad_intercepted()) {
        return;
    }
    ImGui::SetNextWindowPos(ImVec2(16.0f, 16.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.55f);
    ImGui::Begin("##performance", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing |
                     ImGuiWindowFlags_NoInputs);
    if (ps4_settings.show_fps) {
        if (ps4_settings.show_stats && ps4_perf_gpu >= 0) {
            ImGui::Text("Game %.1f FPS   Display %.0f FPS   GPU %d%%", gameFps, displayFps,
                        ps4_perf_gpu);
        } else {
            ImGui::Text("Game %.1f FPS", gameFps);
        }
    }
    if (ps4_pad_intercepted()) {
        ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f),
                           "Controller input held by the PS4 system");
    }
    if (ps4_settings.show_fps && ps4_settings.show_stats && ps4_perf_threads[0] != '\0') {
        ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "%s", ps4_perf_threads);
    }
    ImGui::End();
}

// --- setup help ------------------------------------------------------------------------------

// Until the BIOS files are in place the Xbox can't start: say where they go
void DrawSetupHelp()
{
    const bool haveBootrom = g_config.sys.files.bootrom_path[0] != '\0' &&
                             access(g_config.sys.files.bootrom_path, R_OK) == 0;
    const bool haveFlash = g_config.sys.files.flashrom_path[0] != '\0' &&
                           access(g_config.sys.files.flashrom_path, R_OK) == 0;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    if (haveBootrom && haveFlash) {
        if (ps4_setup_problem != nullptr) {
            ImGui::SetNextWindowPos(ImVec2(screen.x * 0.5f, screen.y * 0.5f), ImGuiCond_Always,
                                    ImVec2(0.5f, 0.5f));
            ImGui::SetNextWindowSize(ImVec2(screen.x * 0.6f, 0.0f));
            ImGui::Begin("Orbis XEMU", nullptr,
                         ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoResize);
            ImGui::TextWrapped("%s", ps4_setup_problem);
            ImGui::End();
        }
        return;
    }
    ImGui::SetNextWindowPos(ImVec2(screen.x * 0.5f, screen.y * 0.5f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::Begin("Orbis XEMU", nullptr,
                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoMove);
    ImGui::TextUnformatted("The Xbox BIOS files are missing.");
    ImGui::Spacing();
    ImGui::TextUnformatted("Copy them to /data/xemu/bios on the PS4 (FTP), then restart:");
    ImGui::BulletText("MCPX boot ROM (512 bytes)%s", haveBootrom ? ": found" : "");
    ImGui::BulletText("flash BIOS (256 KiB or 1 MiB)%s", haveFlash ? ": found" : "");
    ImGui::Spacing();
    ImGui::TextUnformatted("Hard disk image: /data/xemu/hdd/xbox_hdd.qcow2");
    ImGui::TextUnformatted("Games (.iso): /data/xemu/games");
    ImGui::End();
}

// --- the quick menu --------------------------------------------------------------------------

constexpr const char *kGamesDir = "/data/xemu/games";

enum Page { kMain, kGames };
enum Row {
    kResume, kGamesRow, kEject, kReset, kScaling, kFilter, kShowFps, kShowStats, kCpuLayout,
    kResampler, kHrtf, kMonitor, kTlbIndex, kAutoProfile, kAot, kAotRecord, kProfileNow, kQuit,
    kRowCount
};

struct Menu
{
    Page page = kMain;
    int row = 1;                        // an index into kItems (0 is a group name)
    int gameRow = 0;
    std::vector<std::string> games;     // file names in kGamesDir
    // done under the main loop lock (ps4_hud_update): the menu draws without it
    std::string loadPath;
    bool eject = false, reset = false, quit = false, pause = false;
    bool restartNote = false;
} M;

void ScanGames()
{
    M.games.clear();
    if (DIR *dir = opendir(kGamesDir)) {
        while (dirent *e = readdir(dir)) {
            const char *dot = strrchr(e->d_name, '.');
            if (e->d_name[0] != '.' && dot &&
                (strcasecmp(dot, ".iso") == 0 || strcasecmp(dot, ".xiso") == 0)) {
                M.games.emplace_back(e->d_name);
            }
        }
        closedir(dir);
    }
    std::sort(M.games.begin(), M.games.end(), [](const std::string &a, const std::string &b) {
        return strcasecmp(a.c_str(), b.c_str()) < 0;
    });
    M.gameRow = std::min(M.gameRow, std::max(0, (int)M.games.size() - 1));
}

const char *DiscName()
{
    const char *p = g_config.sys.files.dvd_path;
    if (p == nullptr || p[0] == '\0') {
        return "no disc";
    }
    const char *slash = strrchr(p, '/');
    return slash ? slash + 1 : p;
}

// The settings, in groups. note: what a change needs; help: shown on the right.
enum Kind { kHead, kAction, kChoice };
struct Item
{
    Kind kind;
    int row;                // Row, or -1 for a group name
    const char *label;
    const char *note;
    const char *help;
};

const Item kItems[] = {
    { kHead, -1, "GAME", nullptr, nullptr },
    { kAction, kResume, "Resume", nullptr, "Close this menu and go back to the game." },
    { kAction, kGamesRow, "Games...", nullptr, "Pick another game from your library. The disc changes and the Xbox restarts into it." },
    { kAction, kEject, "Eject disc", nullptr, "Take the disc out of the Xbox's DVD drive." },
    { kAction, kReset, "Reset Xbox", nullptr, "Restart the Xbox, like pressing its reset button. Saves on the virtual hard disk are kept." },
    { kHead, -1, "VIDEO", nullptr, nullptr },
    { kChoice, kScaling, "Picture", nullptr, "Fit keeps the game's aspect ratio as large as fits. Stretch fills the whole 16:9 screen. Integer uses whole-number multiples for sharp pixels." },
    { kChoice, kFilter, "Filter", nullptr, "Smooth blends pixels when the picture is scaled. Sharp keeps them square." },
    { kChoice, kShowFps, "Show frame rate", nullptr, "The game's frame rate in the top left corner." },
    { kChoice, kShowStats, "Show load", nullptr, "Adds the GPU and thread load to the frame rate (needs Show frame rate)." },
    { kHead, -1, "AUDIO", nullptr, nullptr },
    { kChoice, kHrtf, "3D audio (HRTF)", nullptr, "Positional audio for headphones, as in xemu." },
    { kChoice, kResampler, "Voice resampling", "(restart)", "Sinc is xemu's default and sounds best. Linear is lighter on the CPU." },
    { kHead, -1, "PERFORMANCE", nullptr, nullptr },
    { kChoice, kCpuLayout, "CPU layout", "(restart)", "Pinned puts each busy emulation thread on a core of its own. Floating lets the system place every thread on every core (as in v00.15)." },
    { kChoice, kAot, "Translated code", "(next game)", "Runs a game's pre-translated code from /data/xemu/aot when there is one for it. Faster; games without it run as usual." },
    { kHead, -1, "ADVANCED", nullptr, nullptr },
    { kChoice, kMonitor, "Monitor log", nullptr, "A line every 5 s in boot-trace.log with the frame rate and thread load." },
    { kChoice, kTlbIndex, "TLB dirty index", "(restart)", "A faster way for the CPU emulation to find dirty pages." },
    { kChoice, kAutoProfile, "Auto profile", nullptr, "Records an 8 s CPU profile in /data/xemu/profiles when a game runs slowly." },
    { kChoice, kAotRecord, "Record for PC", "(next game)", "Writes the code blocks a game runs, for translating it on the PC." },
    { kAction, kProfileNow, "Profile 8 s now", nullptr, "Records an 8 s CPU profile of the emulation threads right now (/data/xemu/profiles)." },
    { kHead, -1, "SYSTEM", nullptr, nullptr },
    { kAction, kQuit, "Quit Orbis XEMU", nullptr, "Close the emulator and go back to the PS4 home screen." },
};
constexpr int kItemCount = (int)(sizeof(kItems) / sizeof(kItems[0]));

// The next row that is not a group name
int StepRow(int from, int dir)
{
    int r = from;
    for (int i = 0; i < kItemCount; i++) {
        r = (r + dir + kItemCount) % kItemCount;
        if (kItems[r].kind != kHead) {
            return r;
        }
    }
    return from;
}

// A row's current value (what the list shows on the right)
std::string Value(int row)
{
    static const char *const scaling[] = { "Fit", "Stretch", "Integer" };
    static const char *const filter[] = { "Smooth", "Sharp" };
    switch (row) {
    case kGamesRow: return DiscName();
    case kScaling: return scaling[ps4_settings.scaling % 3];
    case kFilter: return filter[ps4_settings.filter & 1];
    case kShowFps: return ps4_settings.show_fps ? "On" : "Off";
    case kShowStats: return ps4_settings.show_stats ? "On" : "Off";
    case kCpuLayout: return ps4_settings.cpu_layout == PS4_CPU_PINNED ? "Pinned" : "Floating";
    case kResampler: return ps4_settings.audio_resampler ? "Sinc" : "Linear";
    case kHrtf: return g_config.audio.hrtf ? "On" : "Off";
    case kMonitor: return ps4_settings.monitor_log ? "On" : "Off";
    case kTlbIndex: return ps4_settings.tlb_index ? "On" : "Off";
    case kAutoProfile: return ps4_settings.auto_profile ? "On" : "Off";
    case kAot: return ps4_settings.aot ? "On" : "Off";
    case kAotRecord: return ps4_settings.aot_record ? "On" : "Off";
    }
    return "";
}

bool BiosFound()
{
    return g_config.sys.files.bootrom_path[0] != '\0' && access(g_config.sys.files.bootrom_path, R_OK) == 0 &&
           g_config.sys.files.flashrom_path[0] != '\0' && access(g_config.sys.files.flashrom_path, R_OK) == 0;
}

void Change(int row, int dir)
{
    switch (row) {
    case kScaling: ps4_settings.scaling = (ps4_settings.scaling + 3 + dir) % 3; break;
    case kFilter: ps4_settings.filter ^= 1; break;
    case kShowFps: ps4_settings.show_fps = !ps4_settings.show_fps; break;
    case kShowStats: ps4_settings.show_stats = !ps4_settings.show_stats; break;
    case kCpuLayout: ps4_settings.cpu_layout ^= 1; M.restartNote = true; break;
    case kResampler: ps4_settings.audio_resampler ^= 1; M.restartNote = true; break;
    case kHrtf: g_config.audio.hrtf = !g_config.audio.hrtf; xemu_settings_save(); return;
    case kMonitor: ps4_settings.monitor_log = !ps4_settings.monitor_log; break;
    case kAutoProfile: ps4_settings.auto_profile = !ps4_settings.auto_profile; break;
    case kTlbIndex: ps4_settings.tlb_index = !ps4_settings.tlb_index; M.restartNote = true; break;
    case kAot: ps4_settings.aot = !ps4_settings.aot; ps4_settings_apply_aot(); break;
    case kAotRecord: ps4_settings.aot_record = !ps4_settings.aot_record; ps4_settings_apply_aot(); break;
    default: return;
    }
    ps4_settings_save();
}

void Activate(int row)
{
    switch (row) {
    case kResume: ps4_menu_open = false; break;
    case kGamesRow:
        ps4_menu_open = false;
        if (ps4_emulation_started) {
            M.pause = true;     // the game waits while the library is up (ps4_hud_update)
        }
        ps4_launcher_open();
        break;
    case kEject: M.eject = true; ps4_menu_open = false; break;
    case kReset: M.reset = true; ps4_menu_open = false; break;
    case kQuit: M.quit = true; break;
    case kProfileNow:
        Queue(ps4_profile_now("menu") ? "Profiling 8 s: /data/xemu/profiles" : "A profile is running", false);
        ps4_menu_open = false;
        break;
    default: Change(row, 1); break;
    }
}

void HandleInput()
{
    const uint32_t b = ps4_pad_menu_pressed();
    if (b == 0) {
        return;
    }
    if (M.page == kGames) {
        const int n = (int)M.games.size();
        if (b & ORBIS_PAD_BUTTON_UP) M.gameRow = n ? (M.gameRow + n - 1) % n : 0;
        if (b & ORBIS_PAD_BUTTON_DOWN) M.gameRow = n ? (M.gameRow + 1) % n : 0;
        if ((b & ORBIS_PAD_BUTTON_CROSS) && n) {
            M.loadPath = std::string(kGamesDir) + "/" + M.games[M.gameRow];
            M.page = kMain;
            ps4_menu_open = false;
        }
        if (b & ORBIS_PAD_BUTTON_CIRCLE) M.page = kMain;
        return;
    }
    if (b & ORBIS_PAD_BUTTON_UP) M.row = StepRow(M.row, -1);
    if (b & ORBIS_PAD_BUTTON_DOWN) M.row = StepRow(M.row, 1);
    const int row = kItems[M.row].row;
    if (b & ORBIS_PAD_BUTTON_LEFT) Change(row, -1);
    if (b & ORBIS_PAD_BUTTON_RIGHT) Change(row, 1);
    if (b & ORBIS_PAD_BUTTON_CROSS) Activate(row);
    if (b & ORBIS_PAD_BUTTON_CIRCLE) ps4_menu_open = false;
}

void DrawMenu()
{
    HandleInput();
    if (!ps4_menu_open) {
        M.page = kMain;
        return;
    }
    namespace T = ps4theme;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float s = T::Scale(screen);
    const float left = 120.0f * s, top = 230.0f * s, rowH = 52.0f * s, listW = 900.0f * s;
    const int rows = std::max(1, (int)((screen.y - 180.0f * s - top) / rowH));
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    // over the library it is a screen of its own; over a game, a dark veil
    T::Backdrop(dl, screen, !ps4_launcher_active);

    if (M.page == kGames) {
        T::Header(dl, screen, "Load game", left);
        const int n = (int)M.games.size();
        if (n == 0) {
            dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(left + 30.0f * s, top), T::kText,
                        "No .iso files in /data/xemu/games");
        }
        const int first = std::max(0, std::min(M.gameRow - rows / 2, n - rows));
        for (int i = first; i < n && i < first + rows; i++) {
            T::Row(dl, left, top + (i - first) * rowH, listW, rowH, M.games[i], "", "", i == M.gameRow, T::kDim);
        }
        T::Footer(dl, screen, left, "Cross  Load        Circle  Back");
        return;
    }

    T::Header(dl, screen, ps4_launcher_active ? "Settings" : "Quick menu", left);
    int first = std::max(0, std::min(M.row - rows / 2, kItemCount - rows));
    if (M.row <= 2) {
        first = 0;      // the first group's name stays in view
    }
    for (int i = first; i < kItemCount && i < first + rows; i++) {
        const Item &it = kItems[i];
        const float y = top + (i - first) * rowH;
        if (it.kind == kHead) {
            T::Heading(dl, left, y, listW, rowH, it.label);
            continue;
        }
        std::string value = Value(it.row);
        if (it.kind == kChoice) {
            value = "<  " + value + "  >";
        }
        T::Row(dl, left, y, listW, rowH, it.label, it.note ? it.note : "", value, i == M.row,
               it.kind == kChoice ? T::kLime : T::kDim);
    }

    // right: what the highlighted row does, and the Xbox's state
    const float px = 1100.0f * s, pw = screen.x - left - px;
    const Item &sel = kItems[M.row];
    ImFont *font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize();
    float y = top;
    dl->AddText(T::BigFont(), T::BigSize() * 0.75f, ImVec2(px, y), T::kText, sel.label);
    y += T::BigSize() * 0.75f + 24.0f * s;
    if (sel.help != nullptr) {
        for (const std::string &line : T::Wrap(font, fs, sel.help, pw)) {
            dl->AddText(font, fs, ImVec2(px, y), T::kDim, line.c_str());
            y += fs * 1.4f;
        }
    }
    if (M.restartNote) {
        y += fs * 0.5f;
        dl->AddText(font, fs, ImVec2(px, y), T::kWarn, "Restart Orbis XEMU to apply the changes marked (restart).");
    }
    const float by = screen.y - 520.0f * s, bh = 300.0f * s;
    dl->AddRectFilled(ImVec2(px, by), ImVec2(px + pw, by + bh), IM_COL32(0, 0, 0, 110), 8.0f);
    dl->AddRect(ImVec2(px, by), ImVec2(px + pw, by + bh), T::kGreen, 8.0f, 0, 2.0f);
    const bool bios = BiosFound();
    char cpu[48];
    snprintf(cpu, sizeof(cpu), "%u MHz", ps4_kit_cpu_mhz());
    const char *names[3] = { "BIOS", "Disc", "CPU" };
    const std::string values[3] = { bios ? "found" : "missing: /data/xemu/bios", DiscName(), cpu };
    for (int i = 0; i < 3; i++) {
        const float ly = by + 28.0f * s + i * 84.0f * s;
        dl->AddText(T::SmallFont(), T::SmallSize(), ImVec2(px + 28.0f * s, ly), T::kLime, names[i]);
        dl->AddText(font, fs, ImVec2(px + 28.0f * s, ly + T::SmallSize() + 2.0f * s),
                    (i == 0 && !bios) ? T::kWarn : T::kText,
                    T::Fit(font, fs, values[i], pw - 56.0f * s).c_str());
    }
    T::Footer(dl, screen, left, "Cross  Select        Left / Right  Change        Circle  Close        L3 + R3  Menu");
}
} // namespace

bool ps4_menu_open;

extern "C" void xemu_queue_notification(const char *msg)
{
    fprintf(stderr, "notification: %s\n", msg);
    Queue(msg, false);
}

extern "C" void xemu_queue_error_message(const char *msg)
{
    fprintf(stderr, "error: %s\n", msg);
    Queue(msg, true);
}

extern "C" void ps4_hud_process_sdl_event(const SDL_Event *event)
{
    (void)event;
}

/* the menu's actions that need the emulator: here, under the main loop lock */
extern "C" void ps4_hud_update(void)
{
    if (!M.loadPath.empty()) {
        const bool ok = ps4_load_disc(M.loadPath.c_str());
        Queue(ok ? (std::string("Disc: ") + DiscName()).c_str() : "Couldn't load the disc", !ok);
        M.loadPath.clear();
    }
    if (const char *pick = ps4_launcher_take_pick()) {
        const bool ok = ps4_launch_game(pick);
        Queue(ok ? (std::string("Starting ") + DiscName()).c_str() : "Couldn't start the game", !ok);
    }
    if (M.pause) {
        ps4_pause_emulation(true);
        M.pause = false;
    }
    if (M.eject) {
        ps4_eject_disc();
        M.eject = false;
    }
    if (M.reset) {
        ps4_request_reset();
        M.reset = false;
    }
    if (M.quit) {
        ps4_request_quit();
        M.quit = false;
    }
}

extern "C" void ps4_hud_open_games(void)
{
    ScanGames();
    M.page = kGames;
    ps4_menu_open = true;
}

extern "C" void ps4_hud_draw(void)
{
    ps4theme::ApplyTheme();
    const bool library = ps4_launcher_draw();
    if (!library) {
        DrawPerformance();
    }
    DrawSetupHelp();
    DrawMenu();
    DrawNotification();
}
