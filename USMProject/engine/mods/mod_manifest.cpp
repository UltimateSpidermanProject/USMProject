// NATIVE: bounded RFC 8259 reader shared by manifests, settings and model metadata.
#include "mod_manifest.h"
#include "core/retail_string_hash.h"
#include <algorithm>
#include <charconv>
#include <stdexcept>

namespace openusm::mods {
namespace {
[[noreturn]] void expected(const std::string& file, std::size_t line, const std::string& what) {
    throw std::runtime_error(file + ":" + std::to_string(line) + ": se esperaba " + what);
}
bool digit(char c) { return c >= '0' && c <= '9'; }
struct Reader {
    std::string_view src;
    const std::string& file;
    std::size_t pos = 0, line = 1, nodes = 0;
    [[noreturn]] void bad(const char* what) const { expected(file,line,what); }
    char peek() const { return pos < src.size() ? src[pos] : '\0'; }
    bool eat(char c) {
        if (peek() != c) return false;
        ++pos;
        return true;
    }
    void ws() {
        while (pos < src.size()) {
            if (eat('\n')) ++line;
            else if (eat('\r')) { eat('\n'); ++line; }
            else if (!eat(' ') && !eat('\t')) break;
        }
    }
    unsigned hex4() {
        unsigned n = 0;
        for (int i=0; i<4; ++i) {
            const auto c = retail_ascii_lower(peek());
            if (!digit(c) && !(c >= 'a' && c <= 'f')) bad("cuatro cifras hexadecimales");
            n = n*16 + static_cast<unsigned>(digit(c) ? c-'0' : c-'a'+10);
            ++pos;
        }
        return n;
    }
    static void encode(std::string& out, unsigned cp) {
        if (cp < 128) { out += static_cast<char>(cp); return; }
        if (cp < 2048) out += static_cast<char>(192 | (cp>>6));
        else {
            if (cp < 65536) out += static_cast<char>(224 | (cp>>12));
            else {
                out += static_cast<char>(240 | (cp>>18));
                out += static_cast<char>(128 | ((cp>>12)&63));
            }
            out += static_cast<char>(128 | ((cp>>6)&63));
        }
        out += static_cast<char>(128 | (cp&63));
    }
    std::string quoted() {
        if (!eat('"')) bad("texto entre comillas");
        std::string out;
        while (!eat('"')) {
            if (pos == src.size()) bad("cierre de comillas");
            const auto c = static_cast<unsigned char>(src[pos++]);
            if (c < 32) bad("carácter escapado");
            if (c == '\\') {
                if (eat('u')) {
                    auto u = hex4();
                    if (u >= 0xd800 && u <= 0xdbff) {
                        if (!eat('\\') || !eat('u')) bad("segundo sustituto Unicode");
                        const auto v = hex4();
                        if (v < 0xdc00 || v > 0xdfff) bad("sustituto bajo");
                        u = 65536 + (u-0xd800)*1024 + (v-0xdc00);
                    } else if (u >= 0xdc00 && u <= 0xdfff) bad("sustituto alto");
                    encode(out,u);
                } else {
                    const auto i = std::string_view("\"\\/bfnrt").find(peek());
                    if (i == std::string_view::npos) bad("escape JSON");
                    ++pos;
                    out += "\"\\/\b\f\n\r\t"[i];
                }
            } else if (c < 128) out += static_cast<char>(c);
            else {
                if (c < 194 || c > 244) bad("UTF-8 válido");
                const auto count = c < 224 ? 1u : c < 240 ? 2u : 3u;
                unsigned u = c & (63u >> count);
                for (unsigned i=0; i<count; ++i) {
                    const auto d = static_cast<unsigned char>(peek());
                    if ((d&192) != 128) bad("continuación UTF-8");
                    u = u*64 + (d&63u);
                    ++pos;
                }
                if ((count==2 && u<2048) || (count==3 && u<65536) ||
                    (u>=0xd800 && u<=0xdfff) || u>0x10ffff) bad("UTF-8 válido");
                encode(out,u);
            }
        }
        return out;
    }
    void digits() {
        if (!digit(peek())) bad("dígito");
        while (digit(peek())) ++pos;
    }
    Json read(unsigned depth) {
        if (depth>32 || ++nodes>65536) bad("JSON más pequeño o menos anidado");
        ws();
        Json v;
        v.line = line;
        if (eat('{')) {
            v.type = Json::object;
            ws();
            if (!eat('}')) for (;;) {
                ws();
                const auto key = quoted();
                if (v.fields.count(key)) bad("clave sin repetir");
                ws();
                if (!eat(':')) bad("':'");
                v.fields.emplace(key,read(depth+1));
                ws();
                if (eat('}')) break;
                if (!eat(',')) bad("',' o '}'");
            }
        } else if (eat('[')) {
            v.type = Json::array;
            ws();
            if (!eat(']')) for (;;) {
                v.items.push_back(read(depth+1));
                ws();
                if (eat(']')) break;
                if (!eat(',')) bad("',' o ']'");
            }
        } else if (peek() == '"') { v.type = Json::string; v.value = quoted(); }
        else if (digit(peek()) || peek() == '-') {
            v.type = Json::number;
            const auto start = pos;
            eat('-');
            if (!eat('0')) digits();
            if (eat('.')) digits();
            if (eat('e') || eat('E')) { if (!eat('+')) eat('-'); digits(); }
            v.value = src.substr(start,pos-start);
        } else {
            for (std::string_view literal : {"null","true","false"}) {
                if (src.substr(pos,literal.size()) == literal) {
                    v.type = literal=="null" ? Json::null_value : Json::boolean;
                    pos += literal.size();
                    v.value = literal;
                    return v;
                }
            }
            bad("valor JSON");
        }
        return v;
    }
};
bool among(std::string_view s, std::initializer_list<std::string_view> options) {
    return std::find(options.begin(),options.end(),s) != options.end();
}
} // namespace
const Json* Json::find(std::string_view key) const {
    const auto i = fields.find(key);
    return i == fields.end() ? nullptr : &i->second;
}
const Json& Json::at(std::string_view key) const {
    const auto* p = find(key);
    if (!p) throw std::runtime_error("Falta " + std::string(key));
    return *p;
}
Json parse_json(std::string_view bytes, const std::string& file) {
    Reader r{bytes,file};
    if (bytes.size() > 2u*1024*1024) r.bad("JSON de hasta 2 MiB");
    if (bytes.substr(0,3) == "\xef\xbb\xbf") r.pos = 3;
    auto v = r.read(0);
    r.ws();
    if (r.pos != bytes.size()) r.bad("fin de archivo");
    return v;
}
std::string lower(std::string_view name) {
    std::string s(name);
    for (char& c : s) c = retail_ascii_lower(c);
    return s;
}
std::string pack_key(std::string_view pack) {
    auto s = lower(pack);
    if (s.size()>=7 && s.compare(s.size()-7,7,".pcpack")==0) s.resize(s.size()-7);
    return s;
}
std::uint32_t resource_hash(std::string_view name) {
    if (name.size() >= 2 && name[0]=='0' && retail_ascii_lower(name[1])=='x') {
        std::uint32_t v{};
        const auto end = name.data()+name.size();
        const auto r = std::from_chars(name.data()+2,end,v,16);
        if (name.size()!=10 || r.ec!=std::errc{} || r.ptr!=end)
            throw std::runtime_error("hash 0x y ocho cifras hexadecimales");
        return v;
    }
    return retail_hash(name);
}
bool valid_id(std::string_view id) {
    return !id.empty() && id.size()<=100 && id!="." && id!=".." &&
        id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789._-")==std::string_view::npos;
}
bool safe_relative(std::string_view s) {
    if (s.size()>512) return false;
    for (;;) {
        const auto slash = s.find_first_of("/\\");
        const auto part = s.substr(0,slash);
        if (part.empty() || part.back()=='.' || part.back()==' ' ||
            part.find_first_of(":<>\"|?*")!=std::string_view::npos ||
            std::any_of(part.begin(),part.end(),[](char c){return static_cast<unsigned char>(c)<32;}))
            return false;
        auto base = lower(part.substr(0,part.find('.')));
        while (!base.empty() && base.back()==' ') base.pop_back();
        if (among(base,{"con","prn","aux","nul","conin$","conout$","clock$"})) return false;
        if ((base.substr(0,3)=="com" || base.substr(0,3)=="lpt") &&
            ((base.size()==4 && digit(base[3])) || among(base.substr(3),{"¹","²","³"}))) return false;
        if (slash==std::string_view::npos) return true;
        s.remove_prefix(slash+1);
    }
}
std::string Manifest::describe(const std::string& lang) const {
    for (const auto& key : {lang,std::string("es"),std::string("en")}) {
        const auto i = description.find(key);
        if (i!=description.end()) return i->second;
    }
    return description.empty() ? std::string{} : description.begin()->second;
}
Manifest parse_manifest(std::string_view bytes, const std::string& file) {
    if (bytes.size()>262144) expected(file,1,"mod.json de hasta 256 KiB");
    const auto root = parse_json(bytes,file);
    const auto keys = [&](const Json& obj, std::initializer_list<std::string_view> allowed) {
        if (obj.type!=Json::object) expected(file,obj.line,"objeto");
        for (const auto& kv : obj.fields)
            if (!among(kv.first,allowed)) expected(file,kv.second.line,"clave conocida, recibida "+kv.first);
    };
    keys(root,{"format","id","name","version","author","type","description","tags","editions",
               "requires","incompatible","load_after","changes","mode","character"});
    auto get = [&](const Json& obj, const std::string& key, Json::Type type) -> const Json& {
        const auto* p = obj.find(key);
        if (!p || p->type!=type) expected(file,p ? p->line : obj.line,"campo válido "+key);
        return *p;
    };
    const auto str = [&](const Json& v) {
        if (v.type!=Json::string || v.value.empty() || v.value.size()>4096 ||
            v.value.find('\0')!=std::string::npos) expected(file,v.line,"texto no vacío de hasta 4096 bytes");
        return v.value;
    };
    const auto field = [&](const Json& obj, const char* key) { return str(get(obj,key,Json::string)); };
    const auto& fmt = get(root,"format",Json::number);
    if (fmt.value!="1") expected(file,fmt.line,"format 1");
    Manifest m;
    m.id = field(root,"id");
    if (!valid_id(m.id)) expected(file,root.at("id").line,"id en minúsculas [a-z0-9._-]");
    m.name = field(root,"name");
    m.version = field(root,"version");
    m.author = field(root,"author");
    m.type = field(root,"type");
    if (const auto* p=root.find("mode")) {
        m.mode = str(*p);
        if ((m.type!="skin" && m.type!="model") || !among(m.mode,{"replace","add"})) expected(file,p->line,"skin o model con mode replace o add");
    }
    if (const auto* p=root.find("description")) {
        if (p->type==Json::string) m.description["es"]=str(*p);
        else {
            keys(*p,{"es","en","de","it","fr"});
            for (const auto& kv : p->fields) m.description[kv.first]=str(kv.second);
        }
    }
    const auto list = [&](const std::string& key, std::vector<std::string>& out) {
        if (!root.find(key)) return;
        const auto& arr = get(root,key,Json::array);
        if (arr.items.size()>128) expected(file,arr.line,"lista de hasta 128 elementos");
        for (const auto& v : arr.items) {
            const auto s = str(v);
            if (key=="editions" ? !among(s,{"original","remaster"}) : (key!="tags" && !valid_id(s)))
                expected(file,v.line,"elemento válido de "+key);
            if (std::find(out.begin(),out.end(),s)!=out.end()) expected(file,v.line,"elemento único de "+key);
            out.push_back(s);
        }
    };
    list("tags",m.tags);
    list("editions",m.editions);
    list("requires",m.requires_ids);
    list("incompatible",m.incompatible);
    list("load_after",m.load_after);
    const auto& changes = get(root,"changes",Json::array);
    if (changes.items.size()>512) expected(file,changes.line,"hasta 512 cambios");
    for (const auto& obj : changes.items) {
        keys(obj,{"kind","target","file","pack"});
        Change c;
        c.kind = field(obj,"kind");
        c.target = field(obj,"target");
        c.file = field(obj,"file");
        if (obj.find("pack")) {
            c.pack = pack_key(field(obj,"pack"));
            if (!safe_relative(c.pack) || c.pack.find_first_of("/\\")!=std::string::npos)
                expected(file,obj.at("pack").line,"nombre simple de pack");
        }
        if (c.kind=="pack") {
            const auto key=pack_key(c.target);
            if (!safe_relative(key) || key.find_first_of("/\\")!=std::string::npos || (!c.pack.empty() && key!=c.pack))
                expected(file,obj.at("target").line,"nombre de pack consistente");
            c.pack=key;
        }
        try { c.hash=resource_hash(c.kind=="pack" ? c.pack : c.target); }
        catch (const std::runtime_error& e) { expected(file,obj.at("target").line,e.what()); }
        if (!safe_relative(c.file)) expected(file,obj.at("file").line,"ruta relativa segura");
        std::replace(c.file.begin(),c.file.end(),'\\','/');
        const auto dot=c.file.rfind('.');
        const auto ext=dot==std::string::npos ? "" : lower(c.file.substr(dot));
        if (!((c.kind=="texture" && among(ext,{".png",".dds"})) ||
              (c.kind=="ui" && ext==".png") || (c.kind=="model" && ext==".glb") ||
              (c.kind=="font" && among(ext,{".ttf",".otf",".png"})) ||
              (c.kind=="pack" && ext==".pcpack") || (c.kind=="text" && ext==".json") ||
              (c.kind=="sound" && ext==".wav") || (c.kind=="music" && ext==".wav" && c.pack.empty()) ||
              (c.kind=="gameplay" && ext==".json" && c.pack.empty() && valid_id(c.target) && lower(c.file)!="mod.json")))
            expected(file,obj.at("file").line,"extensión válida para la clase "+c.kind);
        m.changes.push_back(std::move(c));
    }
    // NATIVE: opt out with mode=replace. Legacy hero bundles become choices.
    if (const auto* value=root.find("character")) {
        m.character=lower(str(*value));
        if (m.character=="spider-man" || m.character=="ultimate_spiderman") m.character="spiderman";
        if (!among(m.character,{"spiderman","venom"}))
            expected(file,value->line,"character spiderman o venom");
    }
    if (m.type=="model" || m.type=="skin") {
        for (const auto& c : m.changes) if (m.character.empty()) {
            const auto target=lower(c.target);
            if (c.pack=="venom" || target.rfind("venom",0)==0 || target.rfind("ven_",0)==0) m.character="venom";
            if (c.pack=="ultimate_spiderman" || target.rfind("ultimate_spiderman",0)==0 ||
                target.rfind("us_body",0)==0 || target.rfind("us_head",0)==0) m.character="spiderman";
        }
        if (m.character.empty() && (m.type=="skin" || m.mode=="add")) m.character="spiderman";
        if (!root.find("mode") && !m.character.empty()) m.mode="add";
    }
    return m;
}
} // namespace openusm::mods
