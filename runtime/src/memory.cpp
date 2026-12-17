// Guest memory: one 4 GB host reservation. MEM1 (24 MB) is committed at base + 0x80000000 and
// is reached from both the cached (0x8xxxxxxx) and uncached (0xCxxxxxxx) mirrors because the
// generated code masks addresses with 0xBFFFFFFF.
#include "runtime.h"

#include "platform.h"

#include <cstring>

namespace sh {

uint8_t* g_base = nullptr;
static uint8_t g_locked_cache[kLockedCacheSize];

bool MemoryInit() {
    g_base = (uint8_t*)plat::Reserve(0x100000000ull);
    if (!g_base)
        return false;
    if (!plat::Commit(g_base + 0x80000000u, kGuestRamSize))
        return false;
    std::memset(g_locked_cache, 0, sizeof(g_locked_cache));
    return true;
}


uint8_t* GuestPtr(uint32_t address, uint32_t size) {
    uint32_t phys;
    if (address < kGuestRamSize)
        phys = address;
    else if ((address & 0x3FFFFFFFu) < kGuestRamSize && (address >> 30) == 2)  // 0x8/0x9 and 0xC/0xD
        phys = address & 0x3FFFFFFFu;
    else if (address >= 0xC0000000u && address < 0xC0000000u + kGuestRamSize)
        phys = address - 0xC0000000u;
    else if (address >= 0xE0000000u && address + size <= 0xE0000000u + kLockedCacheSize)
        return g_locked_cache + (address - 0xE0000000u);
    else
        return nullptr;
    if (uint64_t(phys) + size > kGuestRamSize)
        return nullptr;
    return g_base + 0x80000000u + phys;
}

std::string ReadCString(uint32_t ea, size_t max) {
    std::string s;
    for (size_t i = 0; i < max; i++) {
        const uint8_t* p = GuestPtr(ea + (uint32_t)i);
        if (!p || !*p)
            break;
        s += (char)*p;
    }
    return s;
}

// The RAM above 24 MB joins the game heap as one free block behind a fence block at 0x81800000:
// small mallocs keep using the console's 24 MB first, big ones and late stages never run
// out. Notas: docs/notas_codigo.md#memory-extra-ram
bool JoinExtraRam() {
    constexpr uint32_t kHead = 0x8042C0ACu, kTail = 0x8042C0A8u, kFence = 0x80000000u + kMem1Size,
                       kFenceSize = 0x40u, kFree = kFence + kFenceSize;
    // already in this heap: the top of the game's blocks still points at the fence
    if (Read32(kFence + 0x10u) == kFenceSize) {
        const uint32_t below = Read32(kFence + 0xCu);
        if (below >= 0x80000000u && below < kFence && Read32(below + 8u) == kFence)
            return true;
    }
    uint32_t top = Read32(kHead);
    if (top < 0x80000000u || top >= kFence)
        return false;  // no heap yet
    for (uint32_t i = 0; i < 1000000u; ++i) {
        const uint32_t up = Read32(top + 8u);
        if (up < 0x80000000u || up >= kFence)
            break;
        top = up;
    }
    Write32(kFence + 0x0u, 0u);  // allocated
    Write32(kFence + 0x4u, 0u);
    Write32(kFence + 0x8u, kFree);
    Write32(kFence + 0xCu, top);
    Write32(kFence + 0x10u, kFenceSize);
    const uint32_t tail = Read32(kTail);
    Write32(kFree + 0x0u, tail);
    Write32(kFree + 0x4u, 0u);
    Write32(kFree + 0x8u, 0u);
    Write32(kFree + 0xCu, kFence);
    Write32(kFree + 0x10u, kExtraRamSize - kFenceSize);
    Write32(top + 8u, kFence);
    if (IsGuestRam(tail))
        Write32(tail + 4u, kFree);
    else
        Write32(kHead, kFree);
    Write32(kTail, kFree);
    Log("heap: +%u KB en %08X (RAM extra)", (kExtraRamSize - kFenceSize) >> 10, kFree);
    return true;
}

}  // namespace sh
