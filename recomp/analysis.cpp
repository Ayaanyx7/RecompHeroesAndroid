#include "analysis.hpp"

#include <cstdio>
#include <fstream>
#include <sstream>

namespace hr {

bool LoadSymbolMap(const std::filesystem::path& path, std::vector<MapSymbol>* out,
                   std::string* error) {
    std::ifstream file(path);
    if (!file) {
        *error = "can't open symbol map " + path.string();
        return false;
    }
    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#')
            continue;
        std::istringstream in(line);
        std::string addr, size, name;
        if (!(in >> addr >> size >> name))
            continue;
        MapSymbol s;
        s.address = (uint32_t)std::stoul(addr, nullptr, 16);
        s.size = (uint32_t)std::stoul(size, nullptr, 16);
        s.name = name;
        out->push_back(s);
    }
    return true;
}

void Analysis::AddFunction(uint32_t start, uint32_t end, const std::string& name, bool discovered) {
    Function& f = functions_[start];
    f.start = start;
    f.end = end;
    if (f.name.empty())
        f.name = name;
    f.discovered = discovered;
}

const Function* Analysis::FindContaining(uint32_t address) const {
    auto it = functions_.upper_bound(address);
    if (it == functions_.begin())
        return nullptr;
    --it;
    return (address >= it->second.start && address < it->second.end) ? &it->second : nullptr;
}

const Function* Analysis::FindStart(uint32_t address) const {
    auto it = functions_.find(address);
    return it == functions_.end() ? nullptr : &it->second;
}

void Analysis::FixEnds(const Dol& dol) {
    // Functions without a size (or overlapping the next one) end where the next one starts or at
    // the end of their text section.
    for (auto it = functions_.begin(); it != functions_.end(); ++it) {
        Function& f = it->second;
        auto next = std::next(it);
        uint32_t limit = 0;
        for (const Section& s : dol.sections()) {
            if (s.text && f.start >= s.address && f.start < s.address + s.size)
                limit = s.address + s.size;
        }
        if (next != functions_.end() && next->first < limit)
            limit = next->first;
        if (f.end <= f.start || f.end > limit)
            f.end = limit;
    }
}

bool Analysis::DiscoverCallTargets(const Dol& dol) {
    bool added = false;
    std::vector<uint32_t> targets;
    for (const auto& [start, f] : functions_) {
        for (uint32_t pc = f.start; pc < f.end; pc += 4) {
            uint32_t raw;
            if (!dol.Read32(pc, &raw))
                break;
            const uint32_t opcd = raw >> 26;
            if (opcd != 18 && opcd != 16)
                continue;
            const uint32_t target = dol.BranchTargetAt(pc, raw);
            const bool link = raw & 1;
            const bool inside = target >= f.start && target < f.end;
            if (!dol.IsText(target))
                continue;
            if (link && target == pc + 4)
                continue;  // bl $+4 (address materialisation)
            const Function* holder = FindContaining(target);
            if ((link || !inside) && !holder)
                targets.push_back(target);
            else if (link && holder && holder->discovered && holder->start != target)
                targets.push_back(target);  // a call target is always a function entry
        }
    }
    for (uint32_t t : targets) {
        const Function* holder = FindContaining(t);
        if (!holder || (holder->discovered && holder->start != t && !FindStart(t))) {
            AddFunction(t, 0, "", true);
            added = true;
        }
    }
    return added;
}

void Analysis::CollectLabels(const Dol& dol) {
    for (auto& [start, f] : functions_) {
        for (uint32_t pc = f.start; pc < f.end; pc += 4) {
            uint32_t raw;
            if (!dol.Read32(pc, &raw))
                break;
            const uint32_t opcd = raw >> 26;
            if ((opcd == 18 || opcd == 16) && !(raw & 1)) {
                const uint32_t target = dol.BranchTargetAt(pc, raw);
                if (target >= f.start && target < f.end)
                    f.labels.insert(target);
            }
        }
    }
}

void Analysis::CollectDataLabels(const Dol& dol) {
    if (dol.is_rel) {
        for (uint32_t v : dol.code_pointers) {
            auto it = functions_.upper_bound(v);
            if (it == functions_.begin())
                continue;
            --it;
            Function& f = it->second;
            if (v > f.start && v < f.end)
                f.data_labels.insert(v);
        }
        return;
    }
    // Jump tables: words in data sections that point inside a function body.
    for (const Section& s : dol.sections()) {
        if (s.text)
            continue;
        for (uint32_t a = s.address; a + 4 <= s.address + s.size; a += 4) {
            uint32_t v;
            dol.Read32(a, &v);
            if ((v & 3) || !dol.IsText(v))
                continue;
            auto it = functions_.upper_bound(v);
            if (it == functions_.begin())
                continue;
            --it;
            Function& f = it->second;
            if (v > f.start && v < f.end)
                f.data_labels.insert(v);
        }
    }
}

void Analysis::SplitMultiEntry(const std::vector<MapSymbol>& symbols) {
    // Metrowerks register save/restore helpers: every word is an entry point (_savegpr_N ...).
    // Each entry becomes its own function that runs straight through to the shared blr.
    for (const MapSymbol& s : symbols) {
        if (s.name != "__save_gpr" && s.name != "__restore_gpr" && s.name != "__save_fpr" &&
            s.name != "__restore_fpr")
            continue;
        const uint32_t end = s.address + s.size;
        for (uint32_t a = s.address; a < end; a += 4) {
            AddFunction(a, a + 4, a == s.address ? s.name : "", false);
            functions_[a].end = a + 4;
            functions_[a].emit_end = end;
        }
    }
}

bool Analysis::Run(const Dol& dol, const std::vector<MapSymbol>& symbols, std::string* error) {
    for (const MapSymbol& s : symbols) {
        if (!dol.IsText(s.address))
            continue;
        AddFunction(s.address, s.address + s.size, s.name, false);
    }
    if (!FindStart(dol.entry()))
        AddFunction(dol.entry(), 0, "__entry", true);
    if (dol.is_rel) {
        // Function pointers stored in the module's data that land outside every known function.
        for (uint32_t v : dol.code_pointers)
            if (dol.IsText(v) && !FindContaining(v) && !FindStart(v))
                AddFunction(v, 0, "", true);
    }
    if (functions_.empty()) {
        *error = "no functions";
        return false;
    }
    FixEnds(dol);
    SplitMultiEntry(symbols);
    for (int pass = 0; pass < 16 && DiscoverCallTargets(dol); pass++)
        FixEnds(dol);
    CollectLabels(dol);
    CollectDataLabels(dol);
    for (auto& [start, f] : functions_) {
        for (uint32_t l : f.data_labels)
            f.labels.insert(l);
    }
    return true;
}

}  // namespace hr
