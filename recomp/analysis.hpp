// HeroesRecomp - function discovery and control-flow labels.
#pragma once

#include "dol.hpp"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace hr {

struct MapSymbol {
    uint32_t address = 0;
    uint32_t size = 0;
    std::string name;
};

bool LoadSymbolMap(const std::filesystem::path& path, std::vector<MapSymbol>* out,
                   std::string* error);

struct Function {
    uint32_t start = 0;
    uint32_t end = 0;  // exclusive
    uint32_t emit_end = 0;  // if set, code is emitted up to here (multi-entry helpers)
    std::string name;  // symbol name from the map, or empty
    bool discovered = false;
    std::set<uint32_t> labels;       // branch targets inside [start, end)
    std::set<uint32_t> data_labels;  // addresses inside the body referenced from data (jump tables)
};

class Analysis {
public:
    bool Run(const Dol& dol, const std::vector<MapSymbol>& symbols, std::string* error);

    const std::map<uint32_t, Function>& functions() const { return functions_; }
    const Function* FindContaining(uint32_t address) const;
    const Function* FindStart(uint32_t address) const;
    const std::vector<std::string>& warnings() const { return warnings_; }

private:
    void AddFunction(uint32_t start, uint32_t end, const std::string& name, bool discovered);
    void FixEnds(const Dol& dol);
    bool DiscoverCallTargets(const Dol& dol);
    void CollectLabels(const Dol& dol);
    void CollectDataLabels(const Dol& dol);
    void SplitMultiEntry(const std::vector<MapSymbol>& symbols);

    std::map<uint32_t, Function> functions_;
    std::vector<std::string> warnings_;
};

// Branch decoding shared by analysis and emitter.
inline uint32_t BranchTarget(uint32_t raw, uint32_t cia) {
    const uint32_t opcd = raw >> 26;
    if (opcd == 18) {
        int32_t li = (int32_t)((raw & 0x03FFFFFCu) << 6) >> 6;
        return ((raw >> 1) & 1) ? (uint32_t)li : cia + (uint32_t)li;
    }
    // opcd == 16
    int32_t bd = (int16_t)(raw & 0xFFFCu);
    return ((raw >> 1) & 1) ? (uint32_t)bd : cia + (uint32_t)bd;
}

}  // namespace hr
