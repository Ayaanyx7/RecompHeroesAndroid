// Guest memory: one 4 GB host reservation. The guest RAM (kGuestRamSize: the console's 24 MB and the
// heap's extra RAM) is one memory mapped at base + 0x80000000 and at its uncached mirror
// base + 0xC0000000 (plat::ReserveGuest): the generated code adds the address to base, no mask.
#include "runtime.h"

#include "platform.h"

#include <cstring>

namespace sh {

uint8_t* g_base = nullptr;
static uint8_t g_locked_cache[kLockedCacheSize];

bool MemoryInit() {
    g_base = plat::ReserveGuest(kGuestRamSize);
    if (!g_base)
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
constexpr uint32_t kHeapHead = 0x8042C0ACu, kHeapFence = 0x80000000u + kMem1Size;

bool JoinExtraRam() {
    constexpr uint32_t kHead = kHeapHead, kTail = 0x8042C0A8u, kFence = kHeapFence, kFenceSize = 0x40u,
                       kFree = kFence + kFenceSize;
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

// Blocks above the fence in address order (+8 next block up, +0x10 size with the header); a block
// is free when it is in the free list (+0 / +4 set, or the list's only block at its head).
void ForEachUsedRamRange(void (*f)(uint32_t ea, uint32_t bytes, void* user), void* user) {
    f(0x80000000u, kMem1Size, user);
    if (Read32(kHeapFence + 0x10u) != 0x40u)
        return;  // not joined yet: the RAM above 24 MB is unused
    const uint32_t head = Read32(kHeapHead);
    uint32_t b = kHeapFence;
    for (uint32_t i = 0; i < 1000000u && IsGuestRam(b, 0x20u) && b >= kHeapFence; ++i) {
        const uint32_t size = Read32(b + 0x10u), up = Read32(b + 8u);
        if (size < 0x20u || size > kGuestRamEnd - b)
            break;  // not a block header
        const bool free = Read32(b) != 0 || Read32(b + 4u) != 0 || b == head;
        if (!free)
            f(b, size, user);
        if (up <= b)
            break;  // the top block
        b = up;
    }
}

}  // namespace sh
