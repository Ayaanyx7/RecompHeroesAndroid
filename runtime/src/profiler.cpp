// Sampling profiler for the game thread (all guest threads run as fibers on it).
//   SH_PROFILE=<start_seconds>:<duration_seconds>   e.g. 150:20
// Logs the hottest executable offsets ("prof exe+0x...") for llvm-symbolizer.
#include "runtime.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <thread>
#include <map>
#include <unordered_map>
#include <vector>

namespace sh {

void StartProfiler(const char* tag) {
    const char* spec = std::getenv("SH_PROFILE");
    if (!spec)
        return;
    const char* want = std::getenv("SH_PROFILE_THREAD");
    if (std::strcmp(want ? want : "game", tag) != 0)
        return;
    const double start = std::atof(spec);
    const char* colon = std::strchr(spec, ':');
    const double duration = colon ? std::atof(colon + 1) : 10.0;
    HANDLE target = nullptr;
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &target,
                    THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0);
    std::thread([target, start, duration] {
        const auto base = (uintptr_t)GetModuleHandleW(nullptr);
        DWORD64 new_begin = 0;
        {
            void* (*op_new)(size_t) = &::operator new;
            DWORD64 img = 0;
            if (PRUNTIME_FUNCTION fe = RtlLookupFunctionEntry((DWORD64)op_new, &img, nullptr))
                new_begin = img + fe->BeginAddress;
        }
        Sleep((DWORD)(start * 1000));
        std::unordered_map<uintptr_t, uint32_t> hits;
        std::unordered_map<HMODULE, uint32_t> module_hits;
        std::map<std::pair<HMODULE, uintptr_t>, uint32_t> caller_hits;  // (module, first exe frame above it)
        uint32_t total = 0, outside = 0;
        const ULONGLONG end = GetTickCount64() + (ULONGLONG)(duration * 1000);
        timeBeginPeriod(1);
        while (GetTickCount64() < end) {
            if (SuspendThread(target) != (DWORD)-1) {
                CONTEXT c{};
                c.ContextFlags = CONTEXT_FULL;
                if (GetThreadContext(target, &c)) {
                    total++;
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
