// RetroAchievements (rc_client), softcore only. Server calls via curl worker threads; login token
// in retroachievements.ini. RE: docs/achievements.md.
// Notas: docs/notas_codigo.md#retroachievements
#include <algorithm>
#include <aurora/recomp_bridge.h>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

#include "disc_assets.h"
#include "md5.h"
#include "native_menu.h"
#include "runtime.h"
#include "rc_client.h"

#include "platform.h"

#ifndef SH_VERSION
#define SH_VERSION "0.0.0"
#endif

// Layout shared with lib/GXRuntime/graphics/aurora/lib/pc_menu.hpp.
extern "C" {
void aurora_ach_set_api(const AuroraAchApi* api);
void aurora_ach_request_open();
void aurora_ach_request_shot(uint32_t id);
void aurora_ach_unlock_popup(uint32_t id, const char* title, const char* desc);
uint32_t aurora_ach_popup_shown();
uint32_t aurora_ach_popup_sounds();  // once each: the popup's sounds due (1 badge stamp, 2 banner, 4 box)
void aurora_ach_test_layer(int k);   // tests: only the popup's layer k, still
void aurora_ach_popup_hold(float progress, bool possible);
void aurora_ach_popup_dismiss(uint32_t id);
void aurora_ach_request_detail(uint32_t id, bool live);
bool aurora_pcmenu_is_open();
int PADFixedUpHeld(uint32_t port);  // aurora pad.cpp: D-pad up / Up arrow, whatever the remap
}

namespace sh {
bool LoadFileRgba(const std::filesystem::path& path, std::vector<uint8_t>& rgba, uint32_t& w, uint32_t& h);
bool SavePngFile(const std::filesystem::path& path, const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h);
bool SaveJpeg(const std::filesystem::path& path, const uint8_t* rgba, int w, int h, int quality);
}  // namespace sh

namespace {

// Screen states (pc_menu_ach.inc has the same list).
enum AchState : int32_t { kSignedOut = 0, kLoggingIn, kLoading, kReady, kError, kUnknownGame, kDisabled };

// The server adds "Warning: Unknown Emulator" (ids from here on) for clients it does not list: about
// hardcore, which this game never uses. Not an achievement: no row, toast, record or photo.
constexpr uint32_t kWarningId = 101000001u;

rc_client_t* g_client = nullptr;
std::string g_ua = "HeroesRecomp/" SH_VERSION;
std::string g_hash;
bool g_loading = false;
bool g_dirty = false;

// Game-thread work: server responses and menu commands.
std::mutex g_qmutex;
std::vector<std::function<void()>> g_queue;
void Post(std::function<void()> fn) {
    std::lock_guard lk{g_qmutex};
    g_queue.push_back(std::move(fn));
}

// ---- Snapshot for the menu ----
struct Item {
    uint32_t id = 0, points = 0;
    bool unlocked = false;
    float percent = -1.f;
    float rarity = -1.f;
    std::string title, desc, progress, url, url_lock, when;
    bool has_shot = false;
};
std::mutex g_smutex;
AchState g_state = kSignedOut;
std::string g_msg, g_user, g_game;
uint32_t g_user_points = 0;  // casual (softcore) points of the account
// The account's picture: its URL (SH_RA_FAKE: g_avatar_local, a local file for tests).
std::string g_avatar_url, g_avatar_local;
uint32_t g_unlocked = 0, g_total = 0, g_points = 0, g_points_total = 0, g_serial = 1;
std::vector<Item> g_items;
// The unlock's sound: SE_BASIC.mlt sample 16 (the user's pick, SonicHeroesNative/SFX/SE_BASIC_016.wav),
// played by the game's sound manager (the disc's bank, nothing shipped). Id found with SH_SE_SWEEP and a
// recording: 0xE015 (0xE007, the menus' cursor, is sample 5).
constexpr uint32_t kSeAchievement = 0xE015u;
constexpr uint32_t kSeResultBanner = 0xE014u, kSeResultBox = 0xE006u;  // results: banner in, a box drawn

// ---- Unlocks of this memory card (PS4-style): saves/achievements/<card>/unlocks.txt (id, local date,
// title) and <id>.jpg (the game frame at the unlock, 1366x768, quality 75) + <id>_mini.png ----
std::map<uint32_t, std::string> g_when;  // under g_smutex
std::filesystem::path CardDir() {
    const char* card = std::getenv("SH_CARD");
    const std::filesystem::path c =
        card != nullptr && *card ? std::filesystem::path(card) : sh::plat::ExeDir() / "saves" / "MemoryCardA.raw";
    return sh::plat::ExeDir() / "saves" / "achievements" / c.stem();
}
std::string DateText(time_t t) {
    char b[32] = {};
    if (const std::tm* tm = std::localtime(&t); tm != nullptr)
        std::strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", tm);
    return b;
}
void LoadRecords() {
    std::ifstream f(CardDir() / "unlocks.txt");
    std::string line;
    std::lock_guard lk{g_smutex};
    while (std::getline(f, line)) {
        const size_t t1 = line.find('\t'), t2 = line.find('\t', t1 + 1);
        if (t1 == std::string::npos)
            continue;
        const uint32_t id = uint32_t(std::strtoul(line.c_str(), nullptr, 10));
        if (id != 0 && id < kWarningId)
            g_when[id] = line.substr(t1 + 1, t2 == std::string::npos ? std::string::npos : t2 - t1 - 1);
    }
}
bool Record(uint32_t id, std::string title) {  // false: this card has it already
    std::string when;
    {
        std::lock_guard lk{g_smutex};
        if (g_when.count(id) != 0)
            return false;
        when = DateText(std::time(nullptr));
        g_when[id] = when;
    }
    std::replace_if(title.begin(), title.end(), [](char c) { return c == '\t' || c == '\n' || c == '\r'; }, ' ');
    std::error_code ec;
    std::filesystem::create_directories(CardDir(), ec);
    std::ofstream f(CardDir() / "unlocks.txt", std::ios::app);
    f << id << '\t' << when << '\t' << title << '\n';
    return true;
}
bool HasShot(uint32_t id) {
    std::error_code ec;
    return std::filesystem::exists(CardDir() / (std::to_string(id) + "_mini.png"), ec);
}

void SetState(AchState st, const std::string& msg = {}) {
    std::lock_guard lk{g_smutex};
    g_state = st;
    g_msg = msg;
    ++g_serial;
}

void Copy(char* dst, size_t n, const std::string& s) {
    const size_t k = std::min(n - 1, s.size());
    std::memcpy(dst, s.data(), k);
    dst[k] = 0;
}

// ---- Login file ----
std::filesystem::path CredPath() { return sh::plat::ExeDir() / "retroachievements.ini"; }
bool LoadCred(std::string& user, std::string& token) {
    std::ifstream f(CredPath());
    std::string line;
    while (std::getline(f, line)) {
        const size_t eq = line.find('=');
        if (line.empty() || line[0] == ';' || eq == std::string::npos)
            continue;
        auto trim = [](std::string s) {
            const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
            return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
        };
        const std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        if (k == "user")
            user = v;
        else if (k == "token")
            token = v;
    }
    return !user.empty() && !token.empty();
}
void SaveCred(const std::string& user, const std::string& token) {
    std::ofstream f(CredPath(), std::ios::trunc);
    f << "; RetroAchievements sign-in (a token, never the password). Delete this file to sign out.\n"
      << "user = " << user << "\ntoken = " << token << "\n";
}
void DeleteCred() {
    std::error_code ec;
    std::filesystem::remove(CredPath(), ec);
}

// ---- curl ----
std::string OsVersion() {
#ifdef _WIN32
    OSVERSIONINFOW v{};
    v.dwOSVersionInfoSize = sizeof v;
    using Fn = LONG(WINAPI*)(OSVERSIONINFOW*);
    if (HMODULE nt = GetModuleHandleW(L"ntdll.dll"))
        if (auto fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(nt, "RtlGetVersion"))))
            fn(&v);
    char b[64];
    std::snprintf(b, sizeof b, "Windows %lu.%lu.%lu", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber);
    return b;
#else
    utsname u{};
    if (uname(&u) != 0)
        return "Linux";
    return std::string(u.sysname) + " " + u.release;
#endif
}

// Runs curl with args; input (if any) goes to its stdin; stdout into out. Exit code, -1 if not run.
int RunCurl(const std::vector<std::string>& args, const std::string* input, std::string& out) {
#ifdef _WIN32
    wchar_t sys[MAX_PATH];
    const UINT n = GetSystemDirectoryW(sys, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
        return -1;
    auto widen = [](const std::string& s) {
        std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
        return w;
    };
    std::wstring cmd = L"\"" + std::wstring(sys) + L"\\curl.exe\"";
    for (const std::string& a : args)
        cmd += L" \"" + widen(a) + L"\"";  // our args hold no quotes and no trailing backslash
    static std::mutex s_spawn;  // only this child inherits these pipe ends
    HANDLE in_r = nullptr, in_w = nullptr, out_r = nullptr, out_w = nullptr;
    PROCESS_INFORMATION pi{};
    {
        std::lock_guard lk{s_spawn};
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
        if (!CreatePipe(&out_r, &out_w, &sa, 0))
            return -1;
        SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
        if (input != nullptr) {
            if (!CreatePipe(&in_r, &in_w, &sa, 0)) {
                CloseHandle(out_r);
                CloseHandle(out_w);
                return -1;
            }
            SetHandleInformation(in_w, HANDLE_FLAG_INHERIT, 0);
        }
        STARTUPINFOW si{};
        si.cb = sizeof si;
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = in_r;
        si.hStdOutput = out_w;
        si.hStdError = nullptr;
        const BOOL ok =
            CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
        CloseHandle(out_w);
        if (in_r != nullptr)
            CloseHandle(in_r);
        if (!ok) {
            CloseHandle(out_r);
            if (in_w != nullptr)
                CloseHandle(in_w);
            return -1;
        }
    }
    if (in_w != nullptr) {
        size_t done = 0;
        while (done < input->size()) {
            DWORD w = 0;
            if (!WriteFile(in_w, input->data() + done, DWORD(input->size() - done), &w, nullptr) || w == 0)
                break;
            done += w;
        }
        CloseHandle(in_w);
    }
    char buf[16384];
    DWORD got = 0;
    while (ReadFile(out_r, buf, sizeof buf, &got, nullptr) && got > 0)
        out.append(buf, got);
    CloseHandle(out_r);
    WaitForSingleObject(pi.hProcess, 120000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return int(code);
#else
    int op[2], ip[2] = {-1, -1};
    if (pipe2(op, O_CLOEXEC) != 0)
        return -1;
    if (input != nullptr && pipe2(ip, O_CLOEXEC) != 0) {
        close(op[0]);
        close(op[1]);
        return -1;
    }
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, op[1], 1);
    if (input != nullptr)
        posix_spawn_file_actions_adddup2(&fa, ip[0], 0);
    else
        posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    std::vector<std::string> all{"curl"};
    all.insert(all.end(), args.begin(), args.end());
    std::vector<char*> argv;
    for (std::string& a : all)
        argv.push_back(a.data());
    argv.push_back(nullptr);
    pid_t pid = 0;
    const int rc = posix_spawnp(&pid, "curl", &fa, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    close(op[1]);
    if (input != nullptr)
        close(ip[0]);
    if (rc != 0) {
        close(op[0]);
        if (input != nullptr)
            close(ip[1]);
        return -1;
    }
    if (input != nullptr) {
        size_t done = 0;
        while (done < input->size()) {
            const ssize_t w = write(ip[1], input->data() + done, input->size() - done);
            if (w > 0)
                done += size_t(w);
            else if (!(w < 0 && errno == EINTR))
                break;
        }
        close(ip[1]);
    }
    char buf[16384];
    for (;;) {
        const ssize_t r = read(op[0], buf, sizeof buf);
        if (r > 0)
            out.append(buf, size_t(r));
        else if (!(r < 0 && errno == EINTR))
            break;
    }
    close(op[0]);
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {
    }
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
#endif
}

struct HttpResult {
    int status = RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
    std::string body;
};
HttpResult Http(const std::string& url, const std::string* post, const std::string& type) {
    std::vector<std::string> a{"-sS", "--max-time", "30", "--connect-timeout", "10", "-A", g_ua, "-w", "\\n%{http_code}"};
    if (post != nullptr) {
        a.push_back("-H");
        a.push_back("Content-Type: " + (type.empty() ? std::string("application/x-www-form-urlencoded") : type));
        a.push_back("--data-binary");
        a.push_back("@-");
    }
    a.push_back(url);
    std::string out;
    RunCurl(a, post, out);
    HttpResult r;
    const size_t nl = out.rfind('\n');
    if (nl != std::string::npos) {
        const int code = std::atoi(out.c_str() + nl + 1);
        if (code > 0) {
            r.status = code;
            r.body = out.substr(0, nl);
        }
    }
    return r;
}

// ---- rc_client callbacks ----
uint32_t ReadMemory(uint32_t address, uint8_t* buffer, uint32_t num_bytes, rc_client_t*) {
    if (address >= sh::kGuestRamSize)  // all guest RAM: heap blocks can sit above the console's 24 MB
        return 0;
    const uint32_t n = std::min(num_bytes, sh::kGuestRamSize - address);
    std::memcpy(buffer, sh::g_base + 0x80000000u + address, n);
    return n;
}

// SH_RA_DUMP=<file> (tests): every server answer appended to that file with its request kind (r=),
// to see all the server sends per achievement. Never the request (user, token, password) nor the
// login answer (it holds the token).
void DumpAnswer(const std::string& post, const std::string& body) {
#ifndef SH_DEBUG_TOOLS
    (void)post, (void)body;
#else
    static const char* const path = std::getenv("SH_RA_DUMP");
    if (path == nullptr || *path == 0)
        return;
    std::string kind = "?";
    if (const size_t r = post.find("r="); r != std::string::npos && (r == 0 || post[r - 1] == '&'))
        kind = post.substr(r + 2, post.find('&', r) == std::string::npos ? std::string::npos : post.find('&', r) - r - 2);
    if (kind.rfind("login", 0) == 0)
        return;
    static std::mutex mu;
    std::lock_guard lk{mu};
    if (FILE* f = std::fopen(path, "ab")) {
        std::fprintf(f, "==== r=%s (%zu B)\n%s\n", kind.c_str(), body.size(), body.c_str());
        std::fclose(f);
    }
#endif
}

// Server calls still out, per client (game thread). An unlock's or a ping's answer uses its client and the
// client's game, so signing out or switching RetroAchievements off never frees or unloads them under a call:
// the client is retired (no frames, its events and results ignored) and freed with its last answer.
std::map<rc_client_t*, int> g_calls;
std::vector<rc_client_t*> g_retired;
void FreeRetired(rc_client_t* client) {
    const auto it = std::find(g_retired.begin(), g_retired.end(), client);
    if (it == g_retired.end() || g_calls.count(client) != 0)
        return;
    g_retired.erase(it);
    rc_client_destroy(client);
}
void RetireClient() {
    rc_client_t* const client = g_client;
    g_client = nullptr;
    g_loading = false;
    g_dirty = false;
    g_retired.push_back(client);
    FreeRetired(client);
}

void ServerCall(const rc_api_request_t* req, rc_client_server_callback_t cb, void* data, rc_client_t* client) {
    ++g_calls[client];
    const std::string url = req->url != nullptr ? req->url : "";
    const bool has_post = req->post_data != nullptr;
    std::string post = has_post ? req->post_data : "";
    const std::string type = req->content_type != nullptr ? req->content_type : "";
    std::thread([url, has_post, post = std::move(post), type, cb, data, client]() mutable {
        HttpResult r = Http(url, has_post ? &post : nullptr, type);
        DumpAnswer(post, r.body);
        std::fill(post.begin(), post.end(), '\0');  // may hold the password
        Post([r = std::move(r), cb, data, client] {
            rc_api_server_response_t resp{};
            resp.body = r.body.c_str();
            resp.body_length = r.body.size();
            resp.http_status_code = r.status;
            cb(&resp, data);  // may call the server again (a retry): counted before this one is taken off
            if (const auto it = g_calls.find(client); --it->second == 0)
                g_calls.erase(it);
            FreeRetired(client);
        });
    }).detach();
}

void LogMessage(const char* msg, const rc_client_t*) { sh::Log("ra: %s", msg); }

// The signed-in account for the menu: name, casual points, picture (game thread). rc_client keeps the
// points current: the login's, then each unlock's answer.
void ReadUser() {
    const rc_client_user_t* u = rc_client_get_user_info(g_client);
    if (u == nullptr)
        return;
    char url[256];
    std::string av = u->avatar_url != nullptr ? u->avatar_url
                     : rc_client_user_get_image_url(u, url, sizeof url) == RC_OK ? url
                                                                                   : "";
    std::lock_guard lk{g_smutex};
    g_user = u->display_name != nullptr ? u->display_name : (u->username != nullptr ? u->username : "");
    g_user_points = u->score_softcore;
    g_avatar_url = std::move(av);
}

// The menu's list from rc_client (game thread).
void Rebuild() {
    ReadUser();
    g_dirty = false;
    std::vector<Item> items;
    rc_client_user_game_summary_t sum{};
    std::string game;
#ifdef SH_DEBUG_TOOLS
    std::string set_tsv;  // test aid: the set as SH_RA_FAKE_SET reads it (public data, no account)
#endif
    if (const rc_client_game_t* gi = rc_client_get_game_info(g_client); gi != nullptr) {
        game = gi->title != nullptr ? gi->title : "";
        rc_client_get_user_game_summary(g_client, &sum);
        rc_client_achievement_list_t* list = rc_client_create_achievement_list(
            g_client, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
        if (list != nullptr) {
            for (uint32_t b = 0; b < list->num_buckets; ++b)
                for (uint32_t i = 0; i < list->buckets[b].num_achievements; ++i) {
                    const rc_client_achievement_t* a = list->buckets[b].achievements[i];
                    if (a->id >= kWarningId)
                        continue;
                    Item it;
                    it.id = a->id;
                    it.points = a->points;
                    it.unlocked = a->unlocked != RC_CLIENT_ACHIEVEMENT_UNLOCKED_NONE;
                    it.rarity = a->rarity;
                    it.title = a->title != nullptr ? a->title : "";
                    it.desc = a->description != nullptr ? a->description : "";
                    if (a->measured_progress[0] != 0 && !it.unlocked) {
                        it.progress = a->measured_progress;
                        it.percent = a->measured_percent;
                    }
                    char url[256];
                    it.url = a->badge_url != nullptr ? a->badge_url
                             : rc_client_achievement_get_image_url(a, RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED, url,
                                                                   sizeof url) == RC_OK
                                 ? url
                                 : "";
                    it.url_lock = a->badge_locked_url != nullptr ? a->badge_locked_url
                                  : rc_client_achievement_get_image_url(a, RC_CLIENT_ACHIEVEMENT_STATE_ACTIVE, url,
                                                                        sizeof url) == RC_OK
                                      ? url
                                      : "";
                    {
                        std::lock_guard lk{g_smutex};
                        if (auto w = g_when.find(it.id); w != g_when.end())
                            it.when = w->second;
                    }
                    if (it.when.empty() && it.unlocked && a->unlock_time != 0)  // unlocked on the account, not on this card
                        it.when = DateText(a->unlock_time);
                    it.has_shot = HasShot(it.id);
#ifdef SH_DEBUG_TOOLS
                    {
                        auto field = [](std::string s) {
                            for (char& ch : s)
                                if (ch == '\t' || ch == '\n' || ch == '\r')
                                    ch = ' ';
                            return s;
                        };
                        set_tsv += std::to_string(it.id) + '\t' + std::to_string(it.points) + '\t' + field(a->badge_name) +
                                   '\t' + field(it.title) + '\t' + field(it.desc) + '\n';
                    }
#endif
                    items.push_back(std::move(it));
                }
            rc_client_destroy_achievement_list(list);
        }
#ifdef SH_DEBUG_TOOLS
        // ra_badges/set_<game id>.tsv, rewritten when the set changes.
        static std::string s_written;
        if (!set_tsv.empty() && set_tsv != s_written) {
            s_written = set_tsv;
            std::error_code ec;
            const std::filesystem::path dir = sh::plat::UserDataDir() / "ra_badges";
            std::filesystem::create_directories(dir, ec);
            std::ofstream f{dir / ("set_" + std::to_string(gi->id) + ".tsv"), std::ios::binary | std::ios::trunc};
            f << set_tsv;
        }
#endif
    }
    std::lock_guard lk{g_smutex};
    g_items = std::move(items);
    g_game = game;
    g_unlocked = sum.num_unlocked_achievements;
    g_total = sum.num_core_achievements;
    g_points = sum.points_unlocked;
    g_points_total = sum.points_core;
    ++g_serial;
}

void LoadDone(int result, const char* error, rc_client_t* client, void*) {
    if (client != g_client)
        return;  // retired
    g_loading = false;
    if (result == RC_OK) {
        Rebuild();
        SetState(kReady);
        sh::Log("ra: juego cargado (%u logros)", g_total);
    } else if (result == RC_NO_GAME_LOADED) {
        SetState(kUnknownGame, error != nullptr ? error : "");
    } else {
        SetState(kError, error != nullptr ? error : "");
        sh::Log("ra: carga del juego fallida (%d): %s", result, error != nullptr ? error : "");
    }
}

void MaybeLoad() {
    if (g_client == nullptr || g_loading || g_hash.empty() || rc_client_get_user_info(g_client) == nullptr ||
        rc_client_get_game_info(g_client) != nullptr)
        return;
    g_loading = true;
    SetState(kLoading);
    rc_client_begin_load_game(g_client, g_hash.c_str(), LoadDone, nullptr);
}

// userdata != null: signed in with the password (save the token).
void LoginDone(int result, const char* error, rc_client_t* client, void* userdata) {
    if (client != g_client)
        return;  // retired
    const rc_client_user_t* u = rc_client_get_user_info(client);
    if (result == RC_OK && u != nullptr) {
        if (userdata != nullptr && u->username != nullptr && u->token != nullptr)
            SaveCred(u->username, u->token);
        ReadUser();
        sh::Log("ra: sesion iniciada");
        SetState(kLoading);
        MaybeLoad();
        return;
    }
    sh::Log("ra: inicio de sesion fallido (%d): %s", result, error != nullptr ? error : "");
    if (result == RC_INVALID_CREDENTIALS || result == RC_EXPIRED_TOKEN || result == RC_ACCESS_DENIED) {
        if (userdata == nullptr)
            DeleteCred();  // the saved token no longer works
        SetState(kSignedOut, error != nullptr ? error : "");
    } else {
        SetState(userdata == nullptr ? kError : kSignedOut, error != nullptr ? error : "");
    }
}

void Event(const rc_client_event_t* e, rc_client_t* client) {
    if (client != g_client)
        return;  // retired
    switch (e->type) {
    case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED:
        if (e->achievement != nullptr && e->achievement->id >= kWarningId) {
            sh::Log("ra: aviso del servidor (no es logro): %s", e->achievement->title != nullptr ? e->achievement->title : "");
        } else if (e->achievement != nullptr) {
            aurora_ach_unlock_popup(e->achievement->id, e->achievement->title, e->achievement->description);
            if (Record(e->achievement->id, e->achievement->title != nullptr ? e->achievement->title : ""))
                aurora_ach_request_shot(e->achievement->id);  // the first time on this card only
            sh::Log("ra: logro %u desbloqueado", e->achievement->id);
        }
        g_dirty = true;
        break;
    case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_UPDATE:
    case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_SHOW:
    case RC_CLIENT_EVENT_GAME_COMPLETED:
        g_dirty = true;
        break;
    case RC_CLIENT_EVENT_SERVER_ERROR:
        if (e->server_error != nullptr)
            sh::Log("ra: error del servidor: %s", e->server_error->error_message != nullptr ? e->server_error->error_message : "");
        break;
    default:
        break;
    }
}

// rcheevos' GameCube hash (rc_hash_gamecube) over the disc rebuilt from game/sys/. Like rcheevos it
// reads main.dol's segments at their main.dol offsets as absolute disc offsets.
std::string DiscHash() {
    const std::filesystem::path sys = sh::g_game_dir / "sys";
    const std::vector<uint8_t> boot = sh::disc::ReadAll(sys / "boot.bin"), bi2 = sh::disc::ReadAll(sys / "bi2.bin"),
                               app = sh::disc::ReadAll(sys / "apploader.img"), dol = sh::disc::ReadAll(sys / "main.dol");
    if (boot.size() < 0x440 || bi2.size() < 0x2000 || app.size() < 0x20 || dol.size() < 0x100)
        return {};
    auto be32 = [](const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; };
    const uint32_t dol_off = be32(&boot[0x420]);
    if (dol_off < 0x2440u + app.size())
        return {};
    std::vector<uint8_t> disc(size_t(dol_off) + dol.size(), 0);
    std::memcpy(disc.data(), boot.data(), 0x440);
    std::memcpy(disc.data() + 0x440, bi2.data(), 0x2000);
    std::memcpy(disc.data() + 0x2440, app.data(), app.size());
    std::memcpy(disc.data() + dol_off, dol.data(), dol.size());
    if (be32(&disc[0x1C]) != 0xC2339F3Du)
        return {};
    auto read = [&](uint64_t off, uint64_t n, md5_state_t* md5) {
        if (off + n > disc.size())
            return false;
        for (uint64_t done = 0; done < n;) {
            const int k = int(std::min<uint64_t>(n - done, 1u << 20));
            md5_append(md5, disc.data() + off + done, k);
            done += uint64_t(k);
        }
        return true;
    };
    md5_state_t md5;
    md5_init(&md5);
    const uint32_t header = std::min(0x2440u + 0x20u + be32(&disc[0x2454]) + be32(&disc[0x2458]), 1u << 20);
    if (!read(0, header, &md5))
        return {};
    for (int i = 0; i < 18; ++i) {
        const uint32_t off = be32(&disc[dol_off + i * 4]), size = be32(&disc[dol_off + 0x90 + i * 4]);
        if (size != 0 && !read(off, size, &md5))
            return {};
    }
    uint8_t d[16];
    md5_finish(&md5, d);
    char hex[33];
    for (int i = 0; i < 16; ++i)
        std::snprintf(hex + i * 2, 3, "%02x", d[i]);
    return hex;
}

// Account pictures (ApiAvatar) left by an earlier run: one cut short mid-download (crash), and the ra_badges copies older
// builds kept (avatar_*.png).
void RemoveOldAvatars() {
    std::error_code ec;
    for (const std::filesystem::path& dir : {std::filesystem::temp_directory_path(ec), sh::plat::UserDataDir() / "ra_badges"}) {
        if (dir.empty())
            continue;
        std::error_code ec2;
        for (std::filesystem::directory_iterator it(dir, ec2), end; !ec2 && it != end; it.increment(ec2)) {
            // As the system gives it: other programs' files are here too, and a name may have no narrow form (string() throws).
            const std::filesystem::path name = it->path().filename();
            auto starts = [&](const char* prefix) {
                return name.native().starts_with(std::filesystem::path(prefix).native());
            };
            if (starts("sh_ra_avatar_") || (starts("avatar_") && name.extension() == ".png")) {
                std::error_code ec3;
                std::filesystem::remove(it->path(), ec3);
            }
        }
    }
}

// A path as RunCurl's arguments take it.
std::string Utf8(const std::filesystem::path& p) {
    const std::u8string u = p.u8string();
    return {u.begin(), u.end()};
}

// Signs in with the saved account; false: there is none.
bool SignInSaved() {
    std::string user, token;
    if (!LoadCred(user, token))
        return false;
    SetState(kLoggingIn);
    rc_client_begin_login_with_token(g_client, user.c_str(), token.c_str(), LoginDone, nullptr);
    return true;
}

// Signing in or loading the list failed (no network yet, the server down): again every minute.
void RetryAfterError() {
    using Clock = std::chrono::steady_clock;
    static Clock::time_point s_next{};
    if (g_client == nullptr || g_state != kError) {
        s_next = {};
        return;
    }
    const Clock::time_point now = Clock::now();
    if (s_next == Clock::time_point{})
        s_next = now + std::chrono::seconds(60);
    if (now < s_next)
        return;
    s_next = {};
    sh::Log("ra: se intenta otra vez");
    if (rc_client_get_user_info(g_client) != nullptr)
        MaybeLoad();
    else if (!SignInSaved())
        SetState(kSignedOut);
}

bool NewClient() {
    g_client = rc_client_create(ReadMemory, ServerCall);
    if (g_client == nullptr)
        return false;
    rc_client_enable_logging(g_client, RC_CLIENT_LOG_LEVEL_INFO, LogMessage);  // server replies to unlocks in the log
    // RA's rules for recomps: casual only, no hardcore and no encore (one already on the account never
    // triggers again, so only the card it was earned on has its photo).
    rc_client_set_hardcore_enabled(g_client, 0);
    rc_client_set_event_handler(g_client, Event);
    return true;
}

void Start() {
    RemoveOldAvatars();
#ifndef _WIN32
    std::signal(SIGPIPE, SIG_IGN);  // curl gone before its stdin was written
#endif
    if (!NewClient())
        return;
    static bool s_ua = false;  // once: the download threads read it
    if (!s_ua) {
        s_ua = true;
        char clause[64] = {};
        rc_client_get_user_agent_clause(g_client, clause, sizeof clause);
        g_ua = "HeroesRecomp/" SH_VERSION " (" + OsVersion() + ") " + clause;
    }
    std::thread([] {
        std::string h = DiscHash();
        Post([h = std::move(h)] {
            g_hash = h;
            sh::Log("ra: hash del disco %s", h.empty() ? "(ninguno)" : h.c_str());
            if (h.empty())
                SetState(kUnknownGame);
            else
                MaybeLoad();
        });
    }).detach();
    SignInSaved();
}

// ---- Badges: downloaded once into the user data dir, decoded, kept for the menu ----
struct Badge {
    std::vector<uint8_t> rgba;
    uint32_t w = 0, h = 0;
};
std::mutex g_bmutex;
std::map<std::string, Badge> g_badges;
std::mutex g_dl_mutex;
std::condition_variable g_dl_cv;
int g_dl_busy = 0;

bool LoadBadge(const std::string& url, AuroraMenuImage* out) {
    std::string name = url.substr(url.find_last_of('/') + 1);
    name.erase(std::remove_if(name.begin(), name.end(),
                              [](char c) { return !(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' || c == '-'); }),
               name.end());
    if (name.empty() || url.rfind("https://", 0) != 0)
        return false;
    {
        std::lock_guard lk{g_bmutex};
        if (auto it = g_badges.find(name); it != g_badges.end()) {
            *out = {it->second.rgba.data(), it->second.w, it->second.h};
            return true;
        }
    }
    const std::filesystem::path dir = sh::plat::UserDataDir() / "ra_badges";
    const std::filesystem::path file = dir / name;
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) {
        std::unique_lock lk{g_dl_mutex};
        g_dl_cv.wait(lk, [] { return g_dl_busy < 3; });  // three downloads at a time
        ++g_dl_busy;
        lk.unlock();
        std::filesystem::create_directories(dir, ec);
        static std::atomic<unsigned> s_part{0};  // two rows may ask for the same badge at once: a file each
        const std::filesystem::path tmp = dir / (name + "." + std::to_string(s_part++) + ".part");
        std::string out_unused;
        const int code = RunCurl({"-sSf", "--max-time", "20", "-A", g_ua, "-o", Utf8(tmp), url}, nullptr, out_unused);
        if (code == 0)
            std::filesystem::rename(tmp, file, ec);
        else
            std::filesystem::remove(tmp, ec);
        lk.lock();
        --g_dl_busy;
        g_dl_cv.notify_one();
    }
    Badge b;
    if (!sh::LoadFileRgba(file, b.rgba, b.w, b.h) || b.w == 0 || b.h == 0) {
        std::filesystem::remove(file, ec);  // not a picture: downloaded again next time
        return false;
    }
    std::lock_guard lk{g_bmutex};
    const Badge& kept = g_badges.emplace(name, std::move(b)).first->second;
    *out = {kept.rgba.data(), kept.w, kept.h};
    return true;
}

// ---- Menu API (render / loader threads) ----
void ApiStatus(AuroraAchStatus* o) {
    std::lock_guard lk{g_smutex};
    *o = {};
    o->state = g_state;
    o->count = int32_t(g_items.size());
    o->unlocked = g_unlocked, o->total = g_total, o->points = g_points, o->points_total = g_points_total;
    o->serial = g_serial;
    Copy(o->msg, sizeof o->msg, g_msg);
    Copy(o->user, sizeof o->user, g_user);
    Copy(o->game, sizeof o->game, g_game);
    o->user_points = g_user_points;
}
bool ApiItem(int32_t i, AuroraAchItem* o) {
    std::lock_guard lk{g_smutex};
    if (i < 0 || size_t(i) >= g_items.size())
        return false;
    const Item& it = g_items[size_t(i)];
    *o = {};
    o->id = it.id, o->points = it.points, o->unlocked = it.unlocked ? 1 : 0, o->percent = it.percent;
    Copy(o->title, sizeof o->title, it.title);
    Copy(o->desc, sizeof o->desc, it.desc);
    Copy(o->progress, sizeof o->progress, it.progress);
    Copy(o->when, sizeof o->when, it.when);
    o->has_shot = it.has_shot ? 1 : 0;
    o->rarity = it.rarity;
    return true;
}
bool ApiBadge(uint32_t id, bool locked, AuroraMenuImage* o) {
    std::string url;
    {
        std::lock_guard lk{g_smutex};
        for (const Item& it : g_items)
            if (it.id == id)
                url = locked ? it.url_lock : it.url;
    }
    return !url.empty() && LoadBadge(url, o);
}
void ApiLogin(const char* user, const char* password) {
    std::string u = user != nullptr ? user : "", p = password != nullptr ? password : "";
    Post([u, p]() mutable {
        if (g_client == nullptr)
            return;
        SetState(kLoggingIn);
        rc_client_begin_login_with_password(g_client, u.c_str(), p.c_str(), LoginDone, &g_client);
        std::fill(p.begin(), p.end(), '\0');
    });
}
void ApiLogout() {
    Post([] {
        if (g_client == nullptr)
            return;
        RetireClient();
        NewClient();
        DeleteCred();
        {
            std::lock_guard lk{g_smutex};
            g_items.clear();
            g_user.clear();
            g_user_points = 0;
            g_avatar_url.clear();
            g_game.clear();
            g_unlocked = g_total = g_points = g_points_total = 0;
        }
        SetState(kSignedOut);
        sh::Log("ra: sesion cerrada");
    });
}
// PC Settings > Logros > RetroAchievements off: the client retired, the list emptied; the saved account is
// kept for when it is on again.
void Stop() {
    RetireClient();
    {
        std::lock_guard lk{g_smutex};
        g_items.clear();
        g_user.clear();
        g_user_points = 0;
        g_avatar_url.clear();
        g_game.clear();
        g_unlocked = g_total = g_points = g_points_total = 0;
    }
    SetState(kDisabled);
    sh::Log("ra: desactivado");
}
// The unlock's frame (worker thread, from the menu's framebuffer readback): fitted into 1366x768 (black
// bars keep its shape), JPEG quality 75, plus a 384x216 PNG thumbnail for the list.
std::map<uint32_t, Badge> g_photos;  // under g_bmutex
std::map<uint32_t, Badge> g_photos_full;  // under g_bmutex
void ApiShot(const uint8_t* rgba, uint32_t w, uint32_t h, uint32_t id) {
    if (rgba == nullptr || w < 16 || h < 16)
        return;
    constexpr int kW = 1366, kH = 768;
    const float sc = std::min(float(kW) / float(w), float(kH) / float(h));
    const int dw = std::clamp(int(float(w) * sc + 0.5f), 1, kW), dh = std::clamp(int(float(h) * sc + 0.5f), 1, kH);
    const int ox = (kW - dw) / 2, oy = (kH - dh) / 2;
    std::vector<uint8_t> img(size_t(kW) * kH * 4, 0);
    for (size_t i = 3; i < img.size(); i += 4)
        img[i] = 255;
    for (int y = 0; y < dh; ++y) {
        const uint32_t y0 = std::min(h - 1, uint32_t(float(y) / sc));
        const uint32_t y1 = std::clamp(uint32_t(float(y + 1) / sc), y0 + 1, h);
        for (int x = 0; x < dw; ++x) {  // box filter over the source pixels under this one
            const uint32_t x0 = std::min(w - 1, uint32_t(float(x) / sc));
            const uint32_t x1 = std::clamp(uint32_t(float(x + 1) / sc), x0 + 1, w);
            uint32_t acc[3] = {0, 0, 0}, n = 0;
            for (uint32_t sy = y0; sy < y1; ++sy)
                for (uint32_t sx = x0; sx < x1; ++sx, ++n)
                    for (int k = 0; k < 3; ++k)
                        acc[k] += rgba[(size_t(sy) * w + sx) * 4 + k];
            uint8_t* d = &img[(size_t(y + oy) * kW + size_t(x + ox)) * 4];
            for (int k = 0; k < 3; ++k)
                d[k] = uint8_t(acc[k] / std::max(1u, n));
        }
    }
    const std::filesystem::path dir = CardDir();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const bool jpg = sh::SaveJpeg(dir / (std::to_string(id) + ".jpg"), img.data(), kW, kH, 75);
    constexpr int kTw = 384, kTh = 216;
    std::vector<uint8_t> th(size_t(kTw) * kTh * 4);
    for (int y = 0; y < kTh; ++y)
        for (int x = 0; x < kTw; ++x) {
            uint32_t acc[4] = {0, 0, 0, 0}, n = 0;
            for (int sy = y * kH / kTh; sy < (y + 1) * kH / kTh; ++sy)
                for (int sx = x * kW / kTw; sx < (x + 1) * kW / kTw; ++sx, ++n)
                    for (int k = 0; k < 4; ++k)
                        acc[k] += img[(size_t(sy) * kW + size_t(sx)) * 4 + k];
            for (int k = 0; k < 4; ++k)
                th[(size_t(y) * kTw + size_t(x)) * 4 + k] = uint8_t(acc[k] / std::max(1u, n));
        }
    const bool png = sh::SavePngFile(dir / (std::to_string(id) + "_mini.png"), th, kTw, kTh);
    sh::Log("ra: captura del logro %u (%ux%u) jpg=%d mini=%d", id, w, h, jpg ? 1 : 0, png ? 1 : 0);
    {
        std::lock_guard lk{g_bmutex};
        g_photos.erase(id);
        g_photos_full.erase(id);
    }
    std::lock_guard lk{g_smutex};
    for (Item& it : g_items)
        if (it.id == id)
            it.has_shot = png;
    ++g_serial;
}
bool ApiPhoto(uint32_t id, AuroraMenuImage* o) {
    {
        std::lock_guard lk{g_bmutex};
        if (auto it = g_photos.find(id); it != g_photos.end()) {
            *o = {it->second.rgba.data(), it->second.w, it->second.h};
            return true;
        }
    }
    Badge b;
    if (!sh::LoadFileRgba(CardDir() / (std::to_string(id) + "_mini.png"), b.rgba, b.w, b.h) || b.w == 0 || b.h == 0)
        return false;
    std::lock_guard lk{g_bmutex};
    const Badge& kept = g_photos.insert_or_assign(id, std::move(b)).first->second;
    *o = {kept.rgba.data(), kept.w, kept.h};
    return true;
}
// The whole unlock frame (<id>.jpg, 1366x768) for the detail view and full screen. Only Windows
// decodes JPEG here (LoadFileRgba: PNG only elsewhere): there the thumbnail stands in.
bool ApiPhotoFull(uint32_t id, AuroraMenuImage* o) {
    {
        std::lock_guard lk{g_bmutex};
        if (auto it = g_photos_full.find(id); it != g_photos_full.end()) {
            *o = {it->second.rgba.data(), it->second.w, it->second.h};
            return true;
        }
    }
    Badge b;
    if (!sh::LoadFileRgba(CardDir() / (std::to_string(id) + ".jpg"), b.rgba, b.w, b.h) || b.w == 0 || b.h == 0)
        return ApiPhoto(id, o);
    std::lock_guard lk{g_bmutex};
    const Badge& kept = g_photos_full.insert_or_assign(id, std::move(b)).first->second;
    *o = {kept.rgba.data(), kept.w, kept.h};
    return true;
}
// The account picture, in memory only: never kept on disk, so nothing is left behind however the
// game ends. The menu asks for it each time the screen opens (menu thread, blocking): it is downloaded
// again into a temporary file, decoded, the file deleted. Its pixels stay here until the next
// lookup (the menu makes its texture from them before asking again).
Badge g_avatar;  // under g_bmutex
std::filesystem::path AvatarTemp() {
#ifdef _WIN32
    const unsigned long pid = GetCurrentProcessId();
#else
    const unsigned long pid = static_cast<unsigned long>(getpid());
#endif
    std::error_code ec;
    const std::filesystem::path dir = std::filesystem::temp_directory_path(ec);
    return ec ? std::filesystem::path{} : dir / ("sh_ra_avatar_" + std::to_string(pid) + ".img");
}
bool ApiAvatar(AuroraMenuImage* o) {
    std::string url, local;
    {
        std::lock_guard lk{g_smutex};
        url = g_avatar_url, local = g_avatar_local;
    }
    Badge b;
    if (!url.empty()) {
        const std::filesystem::path tmp = AvatarTemp();
        if (tmp.empty() || url.rfind("https://", 0) != 0)
            return false;
        std::string unused;
        const int code = RunCurl({"-sSf", "--max-time", "20", "-A", g_ua, "-o", Utf8(tmp), url}, nullptr, unused);
        const bool ok = code == 0 && sh::LoadFileRgba(tmp, b.rgba, b.w, b.h);
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
        if (!ok)
            return false;
    } else if (local.empty() || !sh::LoadFileRgba(sh::plat::PathFromUtf8(local), b.rgba, b.w, b.h)) {
        return false;
    }
    if (b.w == 0 || b.h == 0)
        return false;
    std::lock_guard lk{g_bmutex};
    g_avatar = std::move(b);
    *o = {g_avatar.rgba.data(), g_avatar.w, g_avatar.h};
    return true;
}
const AuroraAchApi kApi{&ApiStatus, &ApiItem, &ApiBadge, &ApiLogin, &ApiLogout, &ApiShot, &ApiPhoto, &ApiPhotoFull, &ApiAvatar};

}  // namespace

namespace sh {

// EXTRA > Achievements (extra_achievements.cpp): the PC menu frame on the achievements screen.
void AchievementsOpenScreen() {
    aurora_ach_set_api(&kApi);
    aurora_ach_request_open();
}

// Hold D-pad up (pad 1; fixed like the menus' buttons: the pad's D-pad, Up arrow on the keyboard) 0.5 s on an unlock's popup: that achievement's detail
// in the achievements screen, as if chosen in its list. In a stage the game pauses first (its own
// pause menu, START for a few latches: RaPadButtons) and the screen opens over it, so play resumes
// from the pause. Most unlocks come where the game cannot pause (a boss beaten, the goal, an event): there
// the screen opens over the running game (no frozen backdrop; the game gets a neutral pad meanwhile).
namespace {
constexpr uint32_t kActionMode = 0x8029C31Cu;   // ACTION +0x0C: 5 play, 6 pause
constexpr uint32_t kActionPause = 0x8029C330u;  // ACTION +0x20: pausing allowed (0 during events)
constexpr uint16_t kPadStart = 0x1000u;
constexpr int kHoldFrames = 30;
std::atomic<int> g_pause_latches{0};

void PopupHold() {
    static int held = 0, wait = 0;
    static uint32_t pending = 0;  // pausing for this one's screen
    auto open = [](uint32_t id, bool live) {
        aurora_ach_set_api(&kApi);
        aurora_ach_request_detail(id, live);
    };
    const bool stage = StageLoaded();
    const uint32_t mode = stage ? Read32(kActionMode) : 0u;
    if (pending != 0) {  // pausing: the screen once the pause is up, else given up after 1.5 s
        if (mode == 6u ? ++wait > 6 : ++wait > 90) {
            if (mode == 6u)
                open(pending, false);
            pending = 0;
        }
        return;
    }
    const bool menu = aurora_pcmenu_is_open();
    const bool now = !menu && (!stage || mode == 6u || (mode == 5u && Read32(kActionPause) != 0u));
    auto begin = [&](uint32_t id) {  // id's screen: at once, or pausing the stage first
        if (stage && mode == 5u) {
            pending = id;
            wait = 0;
            g_pause_latches = 3;
        } else {
            open(id, false);
        }
    };
    const uint32_t id = aurora_ach_popup_shown();
    const bool show = id != 0 && !menu;
    // Up already held when the popup came (running, with Up arrow as the movement key) does not count.
    static uint32_t s_id = 0;
    static bool s_released = false;
    const bool up = PADFixedUpHeld(0) != 0;
    if (id != s_id)
        s_id = id, s_released = false;
    s_released = s_released || !up;
    held = show && up && s_released ? held + 1 : 0;
    aurora_ach_popup_hold(static_cast<float>(held) / kHoldFrames, show);
    if (held < kHoldFrames)
        return;
    held = 0;
    aurora_ach_popup_hold(0.f, false);
    aurora_ach_popup_dismiss(id);
    if (now)
        begin(id);
    else
        open(id, true);  // it cannot pause: over the running game
}
}  // namespace

uint16_t RaPadButtons() {
    if (g_pause_latches.load(std::memory_order_relaxed) <= 0)
        return 0;
    g_pause_latches.fetch_sub(1, std::memory_order_relaxed);
    return kPadStart;
}

// Every game frame (GXCopyDisp, game thread).
void RaFrame(PPCContext& ctx, uint8_t* base) {
    PopupHold();
    // The popup's sounds, the stage results' own (SE_BASIC.mlt, from the disc): the banner in (0xE014), its
    // box drawn (0xE006), the badge's stamp (0xE015, the rank's).
    // PC Settings > Logros > its volume: the game's own level for a sound (r5 of the call: its volume is 64 plus
    // it, the sound's loudness that over 64 squared, measured; 0 = as the game plays it), on the effects' one.
    if (const uint32_t se = aurora_ach_popup_sounds(); se != 0u && g_settings.ach_volume > 0) {
        const int8_t lv = int8_t(std::lround(64.0 * std::sqrt(g_settings.ach_volume / 100.0)) - 64);
        if (se & 2u)
            sh::menu::PlaySe(ctx, base, kSeResultBanner, lv);
        if (se & 4u)
            sh::menu::PlaySe(ctx, base, kSeResultBox, lv);
        if (se & 1u)
            sh::menu::PlaySe(ctx, base, kSeAchievement, lv);
    }
#ifdef SH_DEBUG_TOOLS
    // SH_SE_SWEEP=<frame>,<first id hex>,<count>,<gap frames>: plays the ids one by one, id k at
    // frame + k * gap + 3 k (k - 1) / 2 (the gaps grow by 3: two sounds heard in a recording tell which ids).
    if (static const char* sw = std::getenv("SH_SE_SWEEP"); sw != nullptr) {
        static int s_f = 0, f0 = 0, n = 0, gap = 90, k = 0;
        static unsigned first = 0;
        if (s_f == 0)
            std::sscanf(sw, "%d,%x,%d,%d", &f0, &first, &n, &gap);
        if (k < n && s_f == f0 + k * gap + 3 * k * (k - 1) / 2) {
            sh::Log("se_sweep: frame %d id 0x%X", s_f, first + unsigned(k));
            sh::menu::PlaySe(ctx, base, first + unsigned(k));
            ++k;
        }
        ++s_f;
    }
#endif
    static bool s_started = false;
    if (!s_started) {
        s_started = true;
        aurora_ach_set_api(&kApi);
        LoadRecords();
#ifdef SH_DEBUG_TOOLS
        if (const char* layer = std::getenv("SH_ACH_LAYER"))
            aurora_ach_test_layer(std::atoi(layer));
        if (const char* fake = std::getenv("SH_RA_FAKE")) {
            // Tests: a made-up list of n entries, no server (the screen's layout and scrolling).
            int n = std::clamp(std::atoi(fake), 1, 200);
            std::lock_guard lk{g_smutex};
            for (int i = 0; i < n; ++i) {
                Item it;
                it.id = uint32_t(i + 1);
                it.points = uint32_t((i % 5 + 1) * 5);
                it.unlocked = i % 3 == 0;
                it.title = "Prueba " + std::to_string(i + 1);
                if (i == 0)  // the set's longest title and description (the unlock popup's size)
                    it.title = "That Giant Ship Was So Cool Looking! Too Bad We Destroyed It!";
                it.desc = "Descripcion larga de prueba para ver el recorte y el texto completo abajo, logro numero " +
                          std::to_string(i + 1) + ".";
                // Every few, the longest a set holds (64-char title, 255-char description).
                if (i % 6 == 3 || i % 6 == 5)
                    it.title = "Maestro absoluto de todas las fases especiales del juego entero";
                if (i % 6 == 2 || i % 6 == 5)
                    it.desc = "Completa todas las misiones extra del Team Sonic, Team Dark, Team Rose y Team Chaotix con "
                              "rango A en cada una de ellas sin perder ni una sola vida y sin usar continuaciones, "
                              "recogiendo ademas todos los anillos de cada fase antes de llegar a la meta final, uf.";
                if (i == 0)
                    it.desc = "Defeat the Egg Albatross with only the Power-type character in under 1 minute and 55 "
                              "seconds as Team Sonic or Dark, or under 1 minute and 20 seconds as Team Rose or Chaotix";
                if (i % 4 == 1) {
                    it.progress = std::to_string(i) + "/10";
                    it.percent = float(i % 10) * 10.f;
                }
                it.rarity = 100.f / float(i + 2) + float(i % 7) * 0.37f;
                if (auto w = g_when.find(it.id); w != g_when.end())
                    it.when = w->second, it.unlocked = true;
                else if (it.unlocked)
                    it.when = "2026-12-" + std::to_string(10 + i % 18) + " 18:4" + std::to_string(i % 10) + ":0" +
                              std::to_string(i % 10);
                it.has_shot = HasShot(it.id);
                g_unlocked += it.unlocked ? 1u : 0u;
                g_points += it.unlocked ? it.points : 0u;
                g_points_total += it.points;
                g_items.push_back(std::move(it));
            }
            // SH_RA_FAKE_SET=<file>: a real set instead (tab-separated lines: id, points, badge, title,
            // description; badges from RetroAchievements' media server), the first entry still locked.
            if (const char* set = std::getenv("SH_RA_FAKE_SET")) {
                std::ifstream f{std::filesystem::u8path(set)};
                std::vector<Item> real;
                for (std::string line; std::getline(f, line);) {
                    if (!line.empty() && line.back() == '\r')
                        line.pop_back();
                    std::vector<std::string> col;
                    for (size_t a = 0;;) {
                        const size_t b = line.find('\t', a);
                        col.push_back(line.substr(a, b == std::string::npos ? std::string::npos : b - a));
                        if (b == std::string::npos)
                            break;
                        a = b + 1;
                    }
                    if (col.size() < 5)
                        continue;
                    Item it;
                    it.id = uint32_t(std::strtoul(col[0].c_str(), nullptr, 10));
                    it.points = uint32_t(std::strtoul(col[1].c_str(), nullptr, 10));
                    it.url = "https://media.retroachievements.org/Badge/" + col[2] + ".png";
                    it.url_lock = "https://media.retroachievements.org/Badge/" + col[2] + "_lock.png";
                    it.title = col[3], it.desc = col[4];
                    it.unlocked = !real.empty();
                    if (it.unlocked)
                        it.when = "2026-12-20 18:00:00";
                    it.has_shot = HasShot(it.id);
                    real.push_back(std::move(it));
                }
                if (!real.empty()) {
                    g_items = std::move(real);
                    g_unlocked = g_points = g_points_total = 0;
                    for (const Item& it : g_items) {
                        g_unlocked += it.unlocked ? 1u : 0u;
                        g_points += it.unlocked ? it.points : 0u;
                        g_points_total += it.points;
                    }
                    n = int(g_items.size());
                }
            }
            g_total = uint32_t(n);
            g_user = "tester";
            g_user_points = 1234;
            if (const char* av = std::getenv("SH_RA_FAKE_AVATAR"))
                g_avatar_local = av;
            g_game = "Sonic Heroes";
            g_state = kReady;
            ++g_serial;
        }
#endif
    }
    // PC Settings > Logros > RetroAchievements (not with the test list, nor SH_NO_RA): on, a client signs in
    // with the saved account; off, none, whether signed in or not.
#ifdef SH_DEBUG_TOOLS
    static const bool s_no_server = std::getenv("SH_RA_FAKE") != nullptr || std::getenv("SH_NO_RA") != nullptr;
#else
    constexpr bool s_no_server = false;
#endif
    if (!s_no_server) {
        if (g_settings.retroachievements && g_client == nullptr) {
            SetState(kSignedOut);
            Start();
        } else if (!g_settings.retroachievements && g_client != nullptr) {
            Stop();
        } else if (!g_settings.retroachievements && g_state != kDisabled) {
            SetState(kDisabled);  // off from the start
        }
        RetryAfterError();
    }
#ifdef SH_DEBUG_TOOLS
    // SH_RA_FAKE_UNLOCK=<frame> (with SH_RA_FAKE): the first entry unlocks then (record, screenshot, toast).
    if (static const char* fu = std::getenv("SH_RA_FAKE_UNLOCK"); fu != nullptr && std::getenv("SH_RA_FAKE") != nullptr) {
        static int s_frame = 0;
        if (++s_frame == std::atoi(fu)) {
            std::string title, desc;
            uint32_t id = 1;
            {
                std::lock_guard lk{g_smutex};
                if (!g_items.empty())
                    id = g_items[0].id, title = g_items[0].title, desc = g_items[0].desc;
            }
            const bool fresh = Record(id, title);
            {
                std::lock_guard lk{g_smutex};
                if (!g_items.empty()) {
                    Item& it = g_items[0];
                    if (!it.unlocked) {
                        ++g_unlocked;
                        g_points += it.points;
                    }
                    it.unlocked = true;
                    it.when = g_when[id];
                }
                ++g_serial;
            }
            aurora_ach_unlock_popup(id, title.c_str(), desc.c_str());
            if (fresh)
                aurora_ach_request_shot(id);
        }
    }
    // SH_RA_FAKE_LOOP=<first frame>,<every n frames> (with SH_RA_FAKE): the first entry's popup again and
    // again (looks and sound), nothing recorded.
    if (static const char* fl = std::getenv("SH_RA_FAKE_LOOP"); fl != nullptr && std::getenv("SH_RA_FAKE") != nullptr) {
        static int s_frame = 0, f0 = 600, every = 480;
        if (s_frame == 0)
            std::sscanf(fl, "%d,%d", &f0, &every);
        if (++s_frame >= f0 && (s_frame - f0) % std::max(60, every) == 0) {
            std::string title, desc;
            uint32_t id = 1;
            {
                std::lock_guard lk{g_smutex};
                if (!g_items.empty())
                    id = g_items[0].id, title = g_items[0].title, desc = g_items[0].desc;
            }
            aurora_ach_unlock_popup(id, title.c_str(), desc.c_str());
        }
    }
#endif
    std::vector<std::function<void()>> work;  // also with no client: the answers of a retired one
    {
        std::lock_guard lk{g_qmutex};
        work.swap(g_queue);
    }
    for (auto& fn : work)
        fn();
    if (g_client != nullptr && g_dirty)
        Rebuild();
}

// Every VI retrace (devices.cpp, game thread): the sets count frames as the console's video fields, like
// Dolphin, so a hit count keeps its time when the game draws one frame every 2 fields (2P at 30 FPS).
void RaRetrace() {
    if (g_client != nullptr)
        rc_client_do_frame(g_client);
}

}  // namespace sh
