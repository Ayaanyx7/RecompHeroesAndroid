// HeroesRecomp - GameCube DOL executable image.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace hr {

struct Section {
    uint32_t address = 0;
    uint32_t size = 0;
    uint32_t file_offset = 0;
    bool text = false;
};

class Dol {
public:
    bool Load(const std::filesystem::path& path, std::string* error);

    const std::vector<Section>& sections() const { return sections_; }
    uint32_t entry() const { return entry_; }
    uint32_t bss_address() const { return bss_address_; }
    uint32_t bss_size() const { return bss_size_; }

    bool IsText(uint32_t address) const;
    bool IsMapped(uint32_t address, uint32_t size = 4) const;
    // Big-endian 32-bit read at a guest address; returns false if unmapped.
    bool Read32(uint32_t address, uint32_t* value) const;
    const std::vector<uint8_t>& bytes() const { return bytes_; }

    // ---- Relocatable modules (.rel) ----
    // The executable section is placed at a virtual address (vbase + file offset). Relocations
    // become branch-target overrides (calls into the DOL / other sections) and immediate
    // expressions over the runtime section bases (g_rel_sec[module][section]).
    bool LoadRel(const std::filesystem::path& path, uint32_t vbase, std::string* error);
    uint32_t BranchTargetAt(uint32_t pc, uint32_t raw) const;
    bool is_rel = false;
    uint32_t rel_id = 0;
    uint32_t text_section = 0, text_vaddr = 0, text_size = 0;
    std::map<uint32_t, uint32_t> branch_targets;  // pc -> absolute/virtual target
    std::map<uint32_t, std::string> imm_exprs;    // pc -> uint16 immediate expression
    std::set<uint32_t> code_pointers;             // virtual text addresses referenced by data

private:
    const Section* Find(uint32_t address, uint32_t size) const;

    std::vector<uint8_t> bytes_;
    std::vector<Section> sections_;
    uint32_t entry_ = 0;
    uint32_t bss_address_ = 0;
    uint32_t bss_size_ = 0;
};

}  // namespace hr
