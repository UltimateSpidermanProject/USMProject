// NATIVE: mod directories contain data only.
#include "mod_library.h"
#include "mod_conflicts.h"
#include "mod_gameplay.h"
#include <algorithm>
#include <fstream>
#include <set>
#include <stdexcept>

namespace openusm::mods {
namespace fs = std::filesystem;
namespace {
template<typename C> bool contains(const C& c, const std::string& id) {
    return std::find(c.begin(),c.end(),id)!=c.end();
}
void reject_links(const fs::path& path) {
    const auto status=fs::symlink_status(path);
    if (fs::is_symlink(status) || (!fs::is_directory(status) && !fs::is_regular_file(status)) ||
        fs::canonical(path)!=fs::absolute(path).lexically_normal())
        throw std::runtime_error("Ruta insegura o ausente: "+path.u8string());
}
void store(const fs::path& dest, const std::string& data) {
    fs::create_directories(dest.parent_path());
    auto tmp=dest;
    tmp+=".tmp";
    if (fs::exists(fs::symlink_status(tmp))) throw std::runtime_error("Temporal ocupado: "+tmp.u8string());
    try {
        std::ofstream f(tmp,std::ios::binary);
        f.exceptions(std::ios::badbit | std::ios::failbit);
        f<<data;
        f.close();
        fs::rename(tmp,dest);
    } catch (...) {
        std::error_code ec;
        fs::remove(tmp,ec);
        throw;
    }
}
} // namespace
std::size_t file_limit(const std::string& kind) {
    if (kind=="gameplay") return kGameplayFileLimit;
    return 1024u*1024u*(kind=="pack" ? 256u : kind=="model" ? 64u :
        kind=="text" ? 2u : kind=="font" ? 16u : 64u);
}
fs::path checked_file(const fs::path& dir, const std::string& name, std::size_t limit) {
    if (!safe_relative(name)) throw std::runtime_error("Ruta inválida: "+name);
    auto path=dir;
    reject_links(path);
    for (const auto& part : fs::u8path(name)) {
        path/=part;
        reject_links(path);
    }
    if (!fs::is_regular_file(path) || fs::hard_link_count(path)!=1)
        throw std::runtime_error("Se requiere un archivo ordinario: "+name);
    const auto n=fs::file_size(path);
    if (n==0 || n>limit) throw std::runtime_error("Tamaño inválido: "+name);
    return path;
}
std::string read_data(const fs::path& dir, const std::string& name, std::size_t limit) {
    const auto path=checked_file(dir,name,limit);
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    const auto len=f.tellg();
    if (len<=0 || static_cast<std::uintmax_t>(len)>limit) throw std::runtime_error("Tamaño inválido: "+name);
    std::string body(static_cast<std::size_t>(len),'\0');
    if (!f.seekg(0).read(body.data(),static_cast<std::streamsize>(len)) || f.peek()!=EOF)
        throw std::runtime_error("Lectura incompleta: "+name);
    return body;
}
State load_state(const fs::path& storage) {
    State result;
    if (storage.empty() || !fs::exists(storage/"mods.json")) return result;
    const auto root=parse_json(read_data(storage,"mods.json",262144),"mods.json");
    const auto list=[&](const char* key,std::vector<std::string>& out) {
        if (const auto* arr=root.find(key)) {
            if (arr->type!=Json::array || arr->items.size()>512) throw std::runtime_error("Lista de mods inválida");
            for (const auto& id : arr->items)
                if (id.type==Json::string && valid_id(id.value) && !contains(out,id.value)) out.push_back(id.value);
        }
    };
    if (root.type!=Json::object) throw std::runtime_error("mods.json: se esperaba objeto");
    list("enabled",result.enabled);
    list("order",result.order);
    list("worn",result.worn);
    const auto* editing=root.find("editing");
    result.editing=editing && editing->type==Json::boolean && editing->value=="true";
    return result;
}
void save_state(const fs::path& storage, const State& state, bool hidden) {
    if (storage.empty() || hidden) return;
    const auto array=[](const std::vector<std::string>& ids) {
        std::string out="[";
        for (const auto& id : ids) if (valid_id(id)) {
            if (out.size()>1) out+=',';
            out+='"'+id+'"';
        }
        return out+"]";
    };
    store(storage/"mods.json","{\"order\":"+array(state.order)+",\"enabled\":"+array(state.enabled)+",\"worn\":"+array(state.worn)+
        ",\"editing\":"+(state.editing?"true":"false")+"}\n");
}
bool previous_crash(const fs::path& storage) {
    std::error_code ec;
    return !storage.empty() && fs::exists(storage/"mods.running",ec);
}
void mark_running(const fs::path& storage, bool active, bool hidden) {
    if (storage.empty() || hidden) return;
    if (active) store(storage/"mods.running","1\n");
    else fs::remove(storage/"mods.running");
}
bool Entry::broken() const {
    return std::any_of(findings.begin(),findings.end(),[](const auto& i){return i.level==Level::error;});
}
void Entry::issue(Level level, const std::string& text) {
    if (findings.size()<128) findings.push_back({level,text});
    else if (level==Level::error && !broken()) findings.back()={level,text};
}
Library discover(const fs::path& root, const std::string& edition, const State& state, bool disabled,
                 const Known& known, const std::vector<std::string_view>& excluded) {
    Library lib;
    lib.edition=edition;
    lib.editing=!disabled && state.editing;
    try {
        if (root.empty() || !fs::exists(root)) return lib;
        reject_links(root);
        std::size_t changes=0;
        for (const auto& d : fs::directory_iterator(root)) {
            const auto name=d.path().filename().u8string();
            if (name.empty() || name[0]=='_' || name[0]=='.') continue;
            std::error_code ec;
            if (!d.is_directory(ec) && !d.is_symlink(ec)) continue;
            if (lib.entries.size()>=512) { lib.notices.emplace_back("Límite de 512 mods"); break; }
            Entry e;
            e.dir=d.path();
            try {
                if (!safe_relative(name)) throw std::runtime_error("Nombre de carpeta inválido");
                e.mod=parse_manifest(read_data(e.dir,"mod.json",262144),(e.dir/"mod.json").u8string());
                if (std::find(excluded.begin(),excluded.end(),e.mod.id)!=excluded.end()) continue;
                changes+=e.mod.changes.size();
                if (changes>4096) {
                    e.mod.changes.clear();
                    throw std::runtime_error("Límite global de 4096 cambios");
                }
                e.requested=!disabled && contains(state.enabled,e.mod.id);
                e.equipped=e.requested && e.mod.mode=="add" && contains(state.worn,e.mod.id);
                for (const auto& c : e.mod.changes) {
                    auto p=checked_file(e.dir,c.file,file_limit(c.kind));
                    if (c.kind=="font" && lower(p.extension().string())==".png")
                        checked_file(e.dir,fs::u8path(c.file).replace_extension(".txt").generic_u8string(),262144);
                }
            } catch (const std::exception& ex) {
                if (e.mod.name.empty()) e.mod.name=name;
                e.fixed.push_back({Level::error,ex.what()});
            }
            lib.entries.push_back(std::move(e));
        }
    } catch (const std::exception& ex) { lib.notices.emplace_back(ex.what()); }
    const auto rank=[&](const Entry& e){return std::find(state.order.begin(),state.order.end(),e.mod.id);};
    std::sort(lib.entries.begin(),lib.entries.end(),[&](const Entry& a,const Entry& b) {
        const auto i=rank(a), j=rank(b);
        return i==j ? a.dir<b.dir : i<j;
    });
    lib.resolve(known);
    return lib;
}
State Library::state() const {
    State s;
    s.editing=editing;
    for (const auto& e : entries) if (valid_id(e.mod.id)) {
        s.order.push_back(e.mod.id);
        if (e.requested) s.enabled.push_back(e.mod.id);
        if (e.requested && e.equipped) s.worn.push_back(e.mod.id);
    }
    return s;
}
void Library::move(std::size_t i, int direction) {
    if (i>=entries.size()) return;
    if (direction<0 && i) std::swap(entries[i],entries[i-1]);
    if (direction>0 && i+1<entries.size()) std::swap(entries[i],entries[i+1]);
}
void Library::resolve(const Known& known) {
    std::map<std::string,std::size_t> ids;
    for (std::size_t i=0; i<entries.size(); ++i) {
        auto& e=entries[i];
        e.findings=e.fixed;
        if (e.mod.id.empty()) continue;
        const auto result=ids.emplace(e.mod.id,i);
        if (!result.second) {
            e.issue(Level::error,"ID repetido: "+e.mod.id);
            entries[result.first->second].issue(Level::error,"ID repetido: "+e.mod.id);
        }
        if (!e.mod.editions.empty() && !contains(e.mod.editions,edition))
            e.issue(Level::error,"Edición incompatible: "+edition);
        for (const auto& c : e.mod.changes) if (known) {
            const auto found=known(c);
            if (found && !*found) e.issue(Level::warning,"Destino desconocido: "+c.target);
        }
        if (e.mod.changes.empty()) e.issue(Level::warning,"Sin cambios");
    }
    std::vector<std::vector<std::size_t>> edges(entries.size());
    for (std::size_t i=0; i<entries.size(); ++i) {
        auto& e=entries[i];
        for (const auto& id : e.mod.incompatible) {
            const auto it=ids.find(id);
            if (it!=ids.end() && entries[it->second].requested && e.requested) {
                e.issue(Level::error,"Incompatible: "+id);
                entries[it->second].issue(Level::error,"Incompatible: "+e.mod.id);
            }
        }
        if (!e.requested) continue;
        auto link=[&](const std::string& id,bool required) {
            const auto it=ids.find(id);
            if (it==ids.end() || !entries[it->second].requested) {
                if (required) e.issue(Level::error,(it==ids.end()?"Falta: ":"Desactivado: ")+id);
            } else edges[i].push_back(it->second);
        };
        for (const auto& id : e.mod.requires_ids) link(id,true);
        for (const auto& id : e.mod.load_after) link(id,false);
    }
    // Traverse dependencies before their consumer, preserving user order for ties.
    std::vector<int> seen(entries.size());
    std::vector<std::size_t> stack, order;
    std::function<void(std::size_t)> visit=[&](std::size_t i){
        if (seen[i]==2) return;
        if (seen[i]==1) {
            for (auto it=std::find(stack.begin(),stack.end(),i); it!=stack.end(); ++it)
                entries[*it].issue(Level::error,"Ciclo de carga: "+entries[i].mod.id);
            return;
        }
        seen[i]=1;
        stack.push_back(i);
        for (const auto j : edges[i]) visit(j);
        stack.pop_back();
        auto& e=entries[i];
        if (e.requested) for (const auto& id : e.mod.requires_ids) {
            const auto it=ids.find(id);
            if (it!=ids.end() && entries[it->second].broken()) e.issue(Level::error,"Requisito inválido: "+id);
        }
        seen[i]=2;
        order.push_back(i);
    };
    for (std::size_t i=0; i<entries.size(); ++i) visit(i);
    std::vector<Entry> sorted;
    sorted.reserve(entries.size());
    for (const auto i : order) sorted.push_back(std::move(entries[i]));
    entries.swap(sorted);
    std::set<std::string> worn;
    for (auto& e : entries) if (e.equipped && (!e.active() || !worn.insert(e.mod.character).second)) e.equipped=false;
    detect_conflicts(*this);
}
const Change* Library::lookup(std::string_view kind, std::uint32_t hash, std::string_view pack,
                              const Entry** owner) const {
    if (owner) *owner=nullptr;
    const auto key=pack_key(pack);
    for (auto e=entries.rbegin(); e!=entries.rend(); ++e) {
        if (!e->applied()) continue;
        for (auto c=e->mod.changes.rbegin(); c!=e->mod.changes.rend(); ++c) {
            if (!c->pack.empty() && c->pack!=key) continue;
            if (c->kind=="pack" && kind!="pack") return nullptr;
            if (c->kind==kind && c->hash==hash) {
                if (owner) *owner=&*e;
                return &*c;
            }
        }
    }
    return nullptr;
}
} // namespace openusm::mods
