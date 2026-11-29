// Sampling profiler for the game thread (all guest threads run as fibers on it).
//   SH_PROFILE=<start_seconds>:<duration_seconds>   e.g. 150:20 (from this thread's start)
//   SH_PROFILE=@<start>:<duration>                  start on the perf.log clock (process start)
//   SH_PROFILE_STACKS=1: also writes prof_stacks.txt (top call chains, 8 frames, any module).
// Logs the hottest executable offsets ("prof exe+0x...") for llvm-symbolizer.
#include "runtime.h"

#ifdef _WIN32
#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <thread>
#include <map>
#include <unordered_map>
#include <vector>

namespace sh {

void StartProfiler(const char* tag) {
    const char* spec = std::getenv("SH_PROFILE");
    if (!spec)
        return;
    // SH_PROFILE_THREAD: game (default), render, or any other thread's description
    // (e.g. "render-worker", "pipeline"), looked up when sampling starts.
    const char* want = std::getenv("SH_PROFILE_THREAD");
    const char* w = want ? want : "game";
    const bool named = std::strcmp(w, "game") != 0 && std::strcmp(w, "render") != 0;
    if (std::strcmp(named ? "game" : w, tag) != 0)
        return;
    const std::wstring wanted(w, w + std::strlen(w));
    const bool absolute = spec[0] == '@';
    const double start = std::atof(absolute ? spec + 1 : spec);
    const char* colon = std::strchr(spec, ':');
    const double duration = colon ? std::atof(colon + 1) : 10.0;
    HANDLE target = nullptr;
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &target,
                    THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0);
    std::thread([target, start, duration, absolute, named, wanted]() mutable {
        const auto base = (uintptr_t)GetModuleHandleW(nullptr);
        DWORD64 new_begin = 0;
        {
            void* (*op_new)(size_t) = &::operator new;
            DWORD64 img = 0;
            if (PRUNTIME_FUNCTION fe = RtlLookupFunctionEntry((DWORD64)op_new, &img, nullptr))
                new_begin = img + fe->BeginAddress;
        }
        if (absolute) {
            while (PerfSeconds() < start)
                Sleep(1);
        } else {
            Sleep((DWORD)(start * 1000));
        }
        if (named) {
            HANDLE found = nullptr;
            HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
            THREADENTRY32 te{sizeof te};
            for (BOOL ok = Thread32First(snap, &te); ok && !found; ok = Thread32Next(snap, &te)) {
                if (te.th32OwnerProcessID != GetCurrentProcessId())
                    continue;
                HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION |
                                          THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
                PWSTR desc = nullptr;
                if (h && SUCCEEDED(GetThreadDescription(h, &desc)) && desc && wanted == desc)
                    found = h;
                else if (h)
                    CloseHandle(h);
                if (desc)
                    LocalFree(desc);
            }
            CloseHandle(snap);
            if (!found)
                return;
            target = found;
        }
        std::unordered_map<uintptr_t, uint32_t> hits;
        std::unordered_map<HMODULE, uint32_t> module_hits;
        std::map<std::pair<HMODULE, uintptr_t>, uint32_t> caller_hits;  // (module, first exe frame above it)
        static const bool s_stacks = std::getenv("SH_PROFILE_STACKS") != nullptr;
        std::map<std::vector<DWORD64>, uint32_t> stack_hits;  // absolute return addresses, leaf first
        uint32_t total = 0, outside = 0;
        const ULONGLONG end = GetTickCount64() + (ULONGLONG)(duration * 1000);
        timeBeginPeriod(1);
        while (GetTickCount64() < end) {
            if (SuspendThread(target) != (DWORD)-1) {
                CONTEXT c{};
                c.ContextFlags = CONTEXT_FULL;
                if (GetThreadContext(target, &c)) {
                    total++;
                    if (s_stacks) {
                        std::vector<DWORD64> chain{c.Rip};
                        CONTEXT u = c;
                        for (int depth = 0; depth < 7; depth++) {
                            DWORD64 image = 0;
                            PRUNTIME_FUNCTION fe = RtlLookupFunctionEntry(u.Rip, &image, nullptr);
                            if (!fe) {
                                u.Rip = *(DWORD64*)u.Rsp;
                                u.Rsp += 8;
                            } else {
                                void* handler_data = nullptr;
                                DWORD64 frame = 0;
                                RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, u.Rip, fe, &u, &handler_data, &frame,
                                                 nullptr);
                            }
                            if (u.Rip == 0)
                                break;
                            chain.push_back(u.Rip);
                        }
                        stack_hits[chain]++;
                    }
                    if (c.Rip >= base && c.Rip < base + 0x10000000)
                        hits[c.Rip - base]++;
                    else {
                        outside++;
                        HMODULE m = nullptr;
                        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                           (LPCWSTR)c.Rip, &m);
                        module_hits[m]++;
                        CONTEXT u = c;
                        for (int depth = 0; depth < 48; depth++) {
                            DWORD64 image = 0;
                            PRUNTIME_FUNCTION fe = RtlLookupFunctionEntry(u.Rip, &image, nullptr);
                            if (!fe) {
                                u.Rip = *(DWORD64*)u.Rsp;
                                u.Rsp += 8;
                            } else {
                                void* handler_data = nullptr;
                                DWORD64 frame = 0;
                                RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, u.Rip, fe, &u, &handler_data, &frame,
                                                 nullptr);
                            }
                            if (u.Rip == 0)
                                break;
                            if (u.Rip >= base && u.Rip < base + 0x10000000) {
                                // Allocation wrappers say nothing: attribute to their caller.
                                DWORD64 img2 = 0;
                                PRUNTIME_FUNCTION fe2 = RtlLookupFunctionEntry(u.Rip, &img2, nullptr);
                                if (fe2 && img2 + fe2->BeginAddress == new_begin && depth < 47)
                                    continue;
                                caller_hits[{m, u.Rip - base}]++;
                                break;
                            }
                        }
                    }
                }
                ResumeThread(target);
            }
            Sleep(1);
        }
        timeEndPeriod(1);
        std::vector<std::pair<uintptr_t, uint32_t>> v(hits.begin(), hits.end());
        std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second > b.second; });
        Log("profile: %u samples, %u outside the exe (drivers/system)", total, outside);
        {
            std::vector<std::pair<std::pair<HMODULE, uintptr_t>, uint32_t>> cv(caller_hits.begin(), caller_hits.end());
            std::sort(cv.begin(), cv.end(), [](auto& a, auto& b) { return a.second > b.second; });
            for (size_t i = 0; i < cv.size() && i < 40; i++) {
                char name[MAX_PATH] = "?";
                if (cv[i].first.first)
                    GetModuleFileNameA(cv[i].first.first, name, MAX_PATH);
                const char* shortname = std::strrchr(name, '\\') ? std::strrchr(name, '\\') + 1 : name;
                Log("prof caller exe+0x%llX %u %s", (unsigned long long)cv[i].first.second, cv[i].second, shortname);
            }
        }
        for (const auto& [m, n] : module_hits) {
            char name[MAX_PATH] = "?";
            if (m)
                GetModuleFileNameA(m, name, MAX_PATH);
            if (n * 100 >= outside)
                Log("prof module %s %u", std::strrchr(name, '\\') ? std::strrchr(name, '\\') + 1 : name, n);
        }
        if (s_stacks) {
            if (FILE* f = std::fopen("prof_stacks.txt", "w")) {
                std::vector<std::pair<std::vector<DWORD64>, uint32_t>> sv(stack_hits.begin(), stack_hits.end());
                std::sort(sv.begin(), sv.end(), [](auto& a, auto& b) { return a.second > b.second; });
                for (size_t i = 0; i < sv.size() && i < 60; i++) {
                    std::fprintf(f, "%u", sv[i].second);
                    for (DWORD64 a : sv[i].first) {
                        HMODULE m = nullptr;
                        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                           (LPCWSTR)a, &m);
                        if (m == (HMODULE)base) {
                            std::fprintf(f, " exe:0x%llX", (unsigned long long)(a - base + 0x140000000ull));
                        } else {
                            char name[MAX_PATH] = "?";
                            if (m)
                                GetModuleFileNameA(m, name, MAX_PATH);
                            const char* sn = std::strrchr(name, '\\') ? std::strrchr(name, '\\') + 1 : name;
                            std::fprintf(f, " %s+0x%llX", sn, (unsigned long long)(a - (DWORD64)m));
                        }
                    }
                    std::fputc('\n', f);
                }
                std::fclose(f);
            }
        }
        if (FILE* f = std::fopen("prof_samples.txt", "w")) {
            for (const auto& [off, n] : v)
                std::fprintf(f, "0x%llX %u\n", (unsigned long long)(off + 0x140000000ull), n);
            std::fclose(f);
        }
        for (size_t i = 0; i < v.size() && i < 60; i++)
            Log("prof exe+0x%llX %u", (unsigned long long)v[i].first, v[i].second);
    }).detach();
}

}  // namespace sh
#else
// Linux: no sampling profiler yet (perf works on the binary).
namespace sh {
void StartProfiler(const char*) {}
}  // namespace sh
#endif
