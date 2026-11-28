#include "dol.hpp"

#include <cstdio>
#include <fstream>
#include <iterator>

namespace hr {
namespace {
uint32_t Be32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}
}  // namespace

bool Dol::Load(const std::filesystem::path& path, std::string* error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        *error = "can't open " + path.string();
        return false;
    }
    bytes_.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (bytes_.size() < 0x100) {
        *error = "DOL too small";
        return false;
    }
    const uint8_t* h = bytes_.data();
    for (uint32_t i = 0; i < 18; i++) {
        Section s;
        s.file_offset = Be32(h + i * 4);
        s.address = Be32(h + 0x48 + i * 4);
        s.size = Be32(h + 0x90 + i * 4);
        s.text = i < 7;
        if (s.size == 0)
            continue;
        if (uint64_t(s.file_offset) + s.size > bytes_.size()) {
            *error = "DOL section out of range";
            return false;
        }
        sections_.push_back(s);
    }
    bss_address_ = Be32(h + 0xD8);
    bss_size_ = Be32(h + 0xDC);
    entry_ = Be32(h + 0xE0);
    return true;
}

const Section* Dol::Find(uint32_t address, uint32_t size) const {
    for (const Section& s : sections_) {
        if (address >= s.address && uint64_t(address) + size <= uint64_t(s.address) + s.size)
            return &s;
    }
    return nullptr;
}

bool Dol::IsText(uint32_t address) const {
    const Section* s = Find(address, 4);
    return s && s->text;
}

bool Dol::IsMapped(uint32_t address, uint32_t size) const { return Find(address, size) != nullptr; }

bool Dol::Read32(uint32_t address, uint32_t* value) const {
    const Section* s = Find(address, 4);
    if (!s)
        return false;
    *value = Be32(bytes_.data() + s->file_offset + (address - s->address));
    return true;
}

uint32_t Dol::BranchTargetAt(uint32_t pc, uint32_t raw) const {
    auto it = branch_targets.find(pc);
    if (it != branch_targets.end())
        return it->second;
    const uint32_t opcd = raw >> 26;
    if (opcd == 18) {
        int32_t li = (int32_t)((raw & 0x03FFFFFCu) << 6) >> 6;
        return ((raw >> 1) & 1) ? (uint32_t)li : pc + (uint32_t)li;
    }
    int32_t bd = (int16_t)(raw & 0xFFFCu);
    return ((raw >> 1) & 1) ? (uint32_t)bd : pc + (uint32_t)bd;
}

bool Dol::LoadRel(const std::filesystem::path& path, uint32_t vbase, std::string* error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        *error = "can't open " + path.string();
        return false;
    }
    bytes_.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    const uint8_t* h = bytes_.data();
    if (bytes_.size() < 0x40) {
        *error = "REL too small";
        return false;
    }
    is_rel = true;
    rel_id = Be32(h);
    const uint32_t nsec = Be32(h + 0x0C), secinfo = Be32(h + 0x10);
    const uint32_t imp = Be32(h + 0x28), imp_size = Be32(h + 0x2C);
    std::vector<std::pair<uint32_t, uint32_t>> secs(nsec);
    for (uint32_t i = 0; i < nsec; i++)
        secs[i] = {Be32(h + secinfo + i * 8), Be32(h + secinfo + i * 8 + 4)};
    auto sec_vaddr = [&](uint32_t i) { return vbase + (secs[i].first & ~1u); };
    auto is_exec = [&](uint32_t i) { return i < nsec && (secs[i].first & 1) && secs[i].second; };
    for (uint32_t i = 0; i < nsec; i++) {
        if (!is_exec(i))
            continue;
        Section s;
        s.address = sec_vaddr(i);
        s.size = secs[i].second;
        s.file_offset = secs[i].first & ~1u;
        s.text = true;
        sections_.push_back(s);
        if (!text_size) {
            text_section = i;
            text_vaddr = s.address;
            text_size = s.size;
        }
    }
    const uint8_t prolog_sec = h[0x30];
    entry_ = is_exec(prolog_sec) ? sec_vaddr(prolog_sec) + Be32(h + 0x34) : text_vaddr;

    char buf[96];
    for (uint32_t e = imp; e + 8 <= imp + imp_size; e += 8) {
        const uint32_t mod = Be32(h + e), rel = Be32(h + e + 4);
        uint32_t cur_sec = 0, cur_off = 0;
        for (uint32_t r = rel; r + 8 <= bytes_.size(); r += 8) {
            const uint16_t off = (uint16_t)(h[r] << 8 | h[r + 1]);
            const uint8_t type = h[r + 2], sec = h[r + 3];
            const uint32_t addend = Be32(h + r + 4);
            if (type == 203)
                break;
            if (type == 202) {
                cur_sec = sec;
                cur_off = 0;
                continue;
            }
            cur_off += off;
            if (type == 201 || type == 0)
                continue;
            // Value of the relocation target.
            std::string value;
            uint32_t target = 0;
            bool target_known = true;
            if (mod == 0) {
                target = addend;
                std::snprintf(buf, sizeof(buf), "0x%08Xu", addend);
                value = buf;
            } else {
                std::snprintf(buf, sizeof(buf), "(g_rel_sec[%u][%u] + 0x%Xu)", mod, sec, addend);
                value = buf;
                if (mod == rel_id && is_exec(sec))
                    target = sec_vaddr(sec) + addend;
                else
                    target_known = false;
            }
            if (is_exec(cur_sec)) {
                const uint32_t pc = (sec_vaddr(cur_sec) + cur_off) & ~3u;  // 16-bit fields sit at +2
                switch (type) {
                case 10:  // R_PPC_REL24
                case 11:  // R_PPC_REL14
                    if (target_known)
                        branch_targets[pc] = target;
                    break;
                case 3:  // ADDR16
                case 4:  // ADDR16_LO
                    imm_exprs[pc] = "(uint16_t)(" + value + ")";
                    break;
                case 5:  // ADDR16_HI
                    imm_exprs[pc] = "(uint16_t)((" + value + ") >> 16)";
                    break;
                case 6:  // ADDR16_HA
                    imm_exprs[pc] = "(uint16_t)(((" + value + ") + 0x8000u) >> 16)";
                    break;
                default:
                    break;
                }
            } else if (type == 1 && mod == rel_id && is_exec(sec)) {
                code_pointers.insert(sec_vaddr(sec) + addend);
            }
        }
    }
    return true;
}

}  // namespace hr
