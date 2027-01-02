// NATIVE: priority is the order after dependency resolution.
#include "mod_conflicts.h"

namespace openusm::mods {
bool overlap(const Change& a, const Change& b) {
    if (a.kind=="gameplay" || b.kind=="gameplay") return false; // separate menus by package
    if (!a.pack.empty() && !b.pack.empty() && a.pack!=b.pack) return false;
    if (a.kind=="pack" || b.kind=="pack") return true;
    return a.kind==b.kind && a.hash==b.hash;
}
void detect_conflicts(Library& lib) {
    for (std::size_t i=0; i<lib.entries.size(); ++i) {
        auto& e=lib.entries[i];
        if (e.broken()) continue;
        for (const auto& change : e.mod.changes) {
            for (std::size_t j=i; j<lib.entries.size(); ++j) {
                auto& next=lib.entries[j];
                if (i!=j && (!e.applied() || !next.applied())) continue;
                if (e.findings.size()>=128 && next.findings.size()>=128) continue;
                for (const auto& other : next.mod.changes) {
                    if (i==j && &change>=&other) continue;
                    if (!overlap(change,other)) continue;
                    if (i==j) {
                        e.issue(Level::warning,"Cambio repetido: "+change.target);
                        continue;
                    }
                    const auto& target=change.kind=="pack" ? other : change;
                    const auto& pack=change.pack.empty() ? other.pack : change.pack;
                    const auto msg=target.kind+" "+target.target+(pack.empty()?"":" ["+pack+"]")+
                        ": "+next.mod.id+" tapa a "+e.mod.id;
                    e.issue(Level::conflict,msg);
                    next.issue(Level::conflict,msg);
                }
            }
        }
    }
}
} // namespace openusm::mods
