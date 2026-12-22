// =============================================================================
//  The saved state of a plug-in (what a DAW keeps in the project), as text:
//      HEMRACK1
//      <control id>=<plain value>        one line per control
//      bypass=0/1                        the DAW's own bypass, always the last line
//
//  Some plug-ins have a control of their own whose id is "bypass" (MASTER BYPASS, IN / OUT ...). There the first
//  "bypass" line is that control and the DAW's bypass is written as "host_bypass". Older projects of those plug-ins
//  carry two "bypass" lines, the control first and the DAW's second: both come back to the right place.
//  Plug-ins without such a control save exactly the same text as before.
// =============================================================================
#pragma once
#include "hybrid/fx/Fx.hpp"

#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace hem::rackvst3 {
inline constexpr char kStateMagic[] = "HEMRACK1\n";

inline bool ownsBypassId(const hc::fx::Effect& e) {
    for (const auto& p : e.params()) if (std::string_view(p.id) == "bypass") return true;
    return false;
}

inline std::string stateText(const hc::fx::Effect& e, bool bypass) {
    std::string out = kStateMagic;
    const auto ps = e.params();
    char b[64];
    for (std::size_t i = 0; i < ps.size(); ++i) {
        std::snprintf(b, sizeof b, "%.9g", static_cast<double>(e.get(static_cast<int>(i))));
        out += std::string(ps[i].id) + "=" + b + "\n";
    }
    out += std::string(ownsBypassId(e) ? "host_bypass=" : "bypass=") + (bypass ? "1" : "0") + "\n";
    return out;
}

// firstStored: PluginInfo's, where the plug-in's memory starts. Memory a state does not carry (saved by an older version)
// goes back to its default: what is there now belongs to the settings being replaced.
inline bool applyStateText(const std::string& text, hc::fx::Effect& e, bool& bypass, int firstStored) {
    if (text.compare(0, sizeof(kStateMagic) - 1, kStateMagic) != 0) return false;
    std::istringstream in(text.substr(sizeof(kStateMagic) - 1));
    std::string line;
    const auto ps = e.params();
    std::vector<bool> seen(ps.size(), false);
    bool controlBypassRead = !ownsBypassId(e);   // true: a "bypass" line is the DAW's
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq);
        const float v = std::strtof(line.c_str() + eq + 1, nullptr);
        if (k == "host_bypass" || (k == "bypass" && controlBypassRead)) { bypass = v >= 0.5f; continue; }
        if (k == "bypass") controlBypassRead = true;
        for (std::size_t i = 0; i < ps.size(); ++i)
            if (k == ps[i].id) { e.set(static_cast<int>(i), v); seen[i] = true; break; }   // unknown ids (other versions) are skipped
    }
    if (firstStored >= 0)
        for (auto i = static_cast<std::size_t>(firstStored); i < ps.size(); ++i)
            if (!seen[i]) e.set(static_cast<int>(i), ps[i].def);
    return true;
}
} // namespace hem::rackvst3
