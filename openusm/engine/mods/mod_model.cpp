// NATIVE: GLB binary buffers only. Reject unsupported features before conversion.
#include "mod_model.h"
#include "mod_manifest.h"
#include "core/retail_string_hash.h"
#include "format/pcmesh_decode.h"
#include "format/pcanim_preview.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <map>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace openusm::mods {
namespace {
void need(bool ok,const char* msg) {
    if (!ok) throw std::runtime_error(std::string("GLB: ")+msg);
}
std::string_view span(std::string_view s,std::size_t offset,std::size_t size) {
    need(offset<=s.size() && size<=s.size()-offset,"datos incompletos");
    return s.substr(offset,size);
}
std::uint32_t word(std::string_view s,std::size_t i,std::size_t n=4) {
    std::uint32_t value=0;
    std::memcpy(&value,span(s,i,n).data(),n);
    return value;
}
unsigned integer(const Json& j) {
    unsigned n{};
    const auto end=j.value.data()+j.value.size();
    const auto r=std::from_chars(j.value.data(),end,n);
    need(j.type==Json::number && r.ptr==end && r.ec==std::errc{},"índice inválido");
    return n;
}
unsigned field(const Json& j,const char* name,unsigned fallback=0) {
    const auto* v=j.find(name);
    return v ? integer(*v) : fallback;
}
const Json& element(const Json& doc,const char* field_name,unsigned id) {
    const auto& v=doc.at(field_name);
    need(v.type==Json::array && id<v.items.size(),"índice fuera de la tabla");
    return v.items.at(id);
}
#include "mod_material_parse.inl" // NATIVE: bounded glTF surface fields
struct Buffer {
    const Json& doc;
    std::string_view bin;
    std::string_view view(unsigned id) const {
        const auto& v=element(doc,"bufferViews",id);
        need(integer(v.at("buffer"))==0,"solo datos internos");
        return span(bin,field(v,"byteOffset"),integer(v.at("byteLength")));
    }
    struct Access {
        std::string_view data;
        unsigned count,stride,component,size;
        std::uint32_t u(unsigned i,unsigned k=0) const { return word(data,std::size_t{i}*stride+k*size,size); }
        float f(unsigned i,unsigned k) const {
            const auto bits=u(i,k);
            float v;
            std::memcpy(&v,&bits,4);
            need(std::isfinite(v) && std::abs(v)<100000.0f,"coordenada inválida");
            return v;
        }
    };
    Access read(const Json& id,const char* shape,unsigned width,bool floating) const {
        const auto& a=element(doc,"accessors",integer(id));
        need(a.at("type").value==shape && !a.find("sparse"),"tipo de accesor no admitido");
        const auto n=integer(a.at("count")),kind=integer(a.at("componentType"));
        need(n && n<=600000,"demasiados elementos");
        need(floating ? kind==5126 : kind==5121 || kind==5123 || kind==5125,"tipo de componente inválido");
        const auto size=kind==5121?1u:kind==5123?2u:4u;
        const auto v=integer(a.at("bufferView"));
        const auto stride=field(element(doc,"bufferViews",v),"byteStride",size*width);
        need(stride>=size*width && stride<=252 && stride%size==0,"paso inválido");
        return {span(view(v),field(a,"byteOffset"),(n-1)*stride+size*width),n,stride,kind,size};
    }
};
} // namespace
Model parse_glb(std::string_view bytes) {
    need(bytes.size()<=64u*1024*1024 && bytes.substr(0,4)=="glTF" && word(bytes,4)==2 &&
         word(bytes,8)==bytes.size() && word(bytes,16)==0x4e4f534a,"cabecera GLB 2.0 inválida");
    const std::size_t json_size=word(bytes,12);
    const auto doc=parse_json(span(bytes,20,json_size),"GLB JSON");
    const auto pos=20+json_size;
    need(doc.at("asset").at("version").value=="2.0" && word(bytes,pos+4)==0x004e4942 &&
        !doc.find("extensionsRequired"),"se requiere GLB 2.0 con BIN");
    const auto& buffers=doc.at("buffers").items;
    need(buffers.size()==1 && !buffers[0].find("uri"),"no se permiten rutas externas");
    const auto bin=span(bytes,pos+8,word(bytes,pos));
    const Buffer buf{doc,span(bin,0,integer(buffers[0].at("byteLength")))};
    Model result;
    if (const auto* skins=doc.find("skins")) {
        need(skins->items.size()==1,"se admite un esqueleto");
        const auto& joints=skins->items.front().at("joints").items;
        need(!joints.empty() && joints.size()<=512,"cantidad de huesos inválida");
        for (const auto& node : joints) {
            auto name=element(doc,"nodes",integer(node)).at("name").value;
            need(!name.empty() && name.size()<=128,"hueso sin nombre");
            result.joint_names.push_back(std::move(name));
        }
    }
    const bool rigged=!result.joint_names.empty();
    std::size_t total=0,images=0;
    if (const auto* pics=doc.find("images")) for (const auto& pic : pics->items) {
        need(!pic.find("uri") && pic.at("mimeType").value=="image/png","solo PNG internos");
        const auto data=buf.view(integer(pic.at("bufferView")));
        images+=data.size();
        need(images<=32u*1024*1024 && result.png.size()<32,"imágenes demasiado grandes");
        result.png.emplace_back(data);
    }
    if (const auto* nodes=doc.find("nodes")) for (const auto& node : nodes->items) if (node.find("mesh"))
        need(!node.find("matrix") && !node.find("scale") && !node.find("rotation") && !node.find("translation"),
             "aplicá las transformaciones en Blender");
    for (const auto& mesh : doc.at("meshes").items) for (const auto& prim : mesh.at("primitives").items) {
        need(field(prim,"mode",4)==4 && !prim.find("targets"),"se requieren triángulos");
        const auto& attrs=prim.at("attributes");
        need(attrs.find("TEXCOORD_0"),"faltan UV");
        const auto xyz=buf.read(attrs.at("POSITION"),"VEC3",3,true);
        const auto normals=buf.read(attrs.at("NORMAL"),"VEC3",3,true);
        const auto uv=buf.read(attrs.at("TEXCOORD_0"),"VEC2",2,true);
        const auto idx=buf.read(prim.at("indices"),"SCALAR",1,false);
        total+=idx.count;
        need(total<=600000 && idx.count%3==0 && xyz.count==normals.count && xyz.count==uv.count,
             "cantidad de índices o vértices inválida");
        Buffer::Access joints{},weights{};
        if (rigged) {
            need(!attrs.find("JOINTS_1") && !attrs.find("WEIGHTS_1"),"máximo cuatro huesos por vértice");
            joints=buf.read(attrs.at("JOINTS_0"),"VEC4",4,false);
            weights=buf.read(attrs.at("WEIGHTS_0"),"VEC4",4,true);
            need(joints.count==xyz.count && weights.count==xyz.count,"pesos incompletos");
        }
        Piece base;
        if (const auto* mat=prim.find("material")) read_glb_style(base,doc,*mat,result.png.size());
        Piece part=base;
        std::map<unsigned,std::uint16_t> used;
        for (unsigned i=0;i<idx.count;i+=3) {
            std::array<Piece::Point,3> tri{};
            auto palette=part.palette;
            for (unsigned k=0;k<3;++k) {
                const auto v=idx.u(i+k);
                need(v<xyz.count,"índice fuera de la malla");
                auto& p=tri[k];
                for (unsigned j=0;j<3;++j) { p.position[j]=xyz.f(v,j); p.normal[j]=normals.f(v,j); }
                p.uv={uv.f(v,0),uv.f(v,1)};
                if (!rigged) continue;
                float sum=0;
                for (unsigned j=0;j<4;++j) {
                    const auto bone=joints.u(v,j);
                    const auto w=weights.f(v,j);
                    need(bone<result.joint_names.size() && w>=0 && w<=1,"hueso o peso inválido");
                    p.weights[j]=w;
                    p.joints[j]=bone;
                    sum+=w;
                    if (w>0 && std::find(palette.begin(),palette.end(),bone)==palette.end()) palette.push_back(bone);
                }
                need(std::abs(sum-1.0f)<0.001f,"los pesos no suman uno");
            }
            if (palette.size()>20 || used.size()>65532) {
                need(result.pieces.size()<1024,"demasiadas piezas");
                result.pieces.push_back(std::move(part));
                part=base;
                used.clear();
                palette.clear();
                for (const auto& v : tri) for (unsigned j=0;j<4;++j) if (v.weights[j]>0 &&
                    std::find(palette.begin(),palette.end(),v.joints[j])==palette.end()) palette.push_back(v.joints[j]);
            }
            part.palette=std::move(palette);
            for (unsigned k=0;k<3;++k) {
                const auto it=used.emplace(idx.u(i+k),static_cast<std::uint16_t>(used.size()));
                if (it.second) part.vertices.push_back(tri[k]);
                part.indices.push_back(it.first->second);
            }
        }
        need(result.pieces.size()<1024,"demasiadas piezas");
        result.pieces.push_back(std::move(part));
    }
    need(!result.pieces.empty(),"sin mallas");
    return result;
}
namespace {
// SOURCE_CODE: pcpack_directory.cpp (TL), pcmesh.h, compile_classic_model.py.
// Append personal geometry only to a private in-memory copy.
std::size_t reserve(Blob& b,std::size_t n,std::size_t align) {
    const auto at=(b.size()+align-1)/align*align;
    need(at<=0xffffff && n<=0xffffff-at,"la malla supera el límite TL2");
    b.resize(at+n);
    return at;
}
void set(Blob& b,std::size_t at,std::size_t n) {
    need(at+4<=b.size() && n<=0xffffffffu,"desplazamiento inválido");
    const auto v=static_cast<std::uint32_t>(n);
    std::memcpy(b.data()+at,&v,4);
}
std::string bone(std::string name) {
    name=lower(name);
    name.erase(std::remove_if(name.begin(),name.end(),[](char c){return c=='_' || c==' ' || c=='-';}),name.end());
    if (name.substr(0,5)=="bip01") name.erase(0,5);
    return name;
}
void write_mesh(Blob& out,const format::Pcmesh& parsed,const format::PcmeshMesh& mesh,
                const Model& model,const Blob& game,std::uint32_t identity) {
    const bool skin=mesh.bone_count()!=0;
    need(skin==!model.joint_names.empty(),"se requiere un modelo compatible con los huesos del destino");
    std::map<std::string,std::uint16_t> slots;
    if (skin) {
        const auto dir=format::parse_pcpack_directory(game.data(),game.size());
        need(bool(dir),"falta el pack de esqueletos");
        for (const auto& row : dir->tl_entries) if (row.tl_type==11 && row.name_hash==identity) {
            const auto bytes=format::pcpack_payload_view(game.data(),game.size(),row);
            if (!bytes) continue;
            const auto rig=format::export_classic_pc_rig({bytes->data,bytes->size},{out.data(),out.size()},mesh);
            if (!rig) continue;
            for (std::size_t i=0;i<rig->size() && i<mesh.bone_count();++i)
                slots.emplace(bone(rig->at(i).name),static_cast<std::uint16_t>(i));
            break;
        }
        need(!slots.empty(),"no se reconoce el esqueleto destino");
    }
    const auto header=parsed.directory.at(mesh.directory_index).object_span().offset;
    const auto table=reserve(out,model.pieces.size()*8,8);
    std::size_t triangles=0;
    for (std::size_t i=0;i<model.pieces.size();++i) {
        const auto& p=model.pieces[i];
        const format::PcmeshSection* sample=nullptr;
        for (const auto& s : mesh.sections) if (s.stride()==(skin?64u:24u) &&
            lower(s.vertex_definition_name.text())==(skin?"usperson":"smsimple")) {
            if (!sample || lower(p.material)==lower(s.material_name.text())) sample=&s;
        }
        need(sample!=nullptr,"declaración de vértices incompatible");
        const auto stride=sample->stride();
        const auto sec=reserve(out,96,16);
        std::memcpy(out.data()+sec,sample->raw_words.data(),96);
        set(out,table+i*8+4,sec);
        const auto pal=skin ? reserve(out,p.palette.size()*2,4) : 0u;
        for (std::size_t j=0;j<p.palette.size();++j) {
            const auto& name=model.joint_names.at(p.palette[j]);
            const auto slot=slots.find(bone(name));
            if (slot==slots.end()) throw std::runtime_error("GLB: hueso desconocido "+name);
            std::memcpy(out.data()+pal+j*2,&slot->second,2);
        }
        const auto vb=reserve(out,p.vertices.size()*stride,64);
        for (std::size_t j=0;j<p.vertices.size();++j) {
            const auto& v=p.vertices[j];
            auto* dest=out.data()+vb+stride*j;
            std::memcpy(dest,v.position.data(),12);
            std::memcpy(dest+(skin?24:12),v.uv.data(),8);
            if (skin) {
                std::memcpy(dest+12,v.normal.data(),12);
                for (unsigned k=0;k<4;++k) if (v.weights[k]>0) {
                    const auto index=std::find(p.palette.begin(),p.palette.end(),v.joints[k]);
                    need(index!=p.palette.end(),"paleta inválida");
                    const auto local=static_cast<float>(index-p.palette.begin());
                    std::memcpy(dest+32+4*k,&local,4);
                }
                std::memcpy(dest+48,v.weights.data(),16);
            } else std::memset(dest+20,255,4);
        }
        const auto ib=reserve(out,p.indices.size()*2,4);
        for (std::size_t j=0;j<p.indices.size();j+=3) {
            const std::uint16_t tri[]={p.indices[j],p.indices[j+2],p.indices[j+1]};
            std::memcpy(out.data()+ib+j*2,tri,6);
        }
        set(out,sec+8,p.palette.size());
        set(out,sec+12,pal);
        set(out,sec+40,4);
        set(out,sec+44,p.indices.size());
        set(out,sec+48,ib);
        set(out,sec+56,p.vertices.size());
        set(out,sec+60,vb);
        set(out,sec+64,p.vertices.size()*stride);
        triangles+=p.indices.size()/3;
    }
    set(out,header+8,model.pieces.size());
    set(out,header+12,table);
    set(out,header+60,triangles);
}
} // namespace
void patch_mesh(Blob& donor,std::uint32_t target,const Model& model,const Blob& skeletons) {
    const auto dir=format::parse_pcpack_directory(donor.data(),donor.size());
    need(bool(dir),"pack donante inválido");
    for (const auto& row : dir->tl_entries) if (row.tl_type==2 && row.payload_size) {
        const auto data=format::pcpack_payload_view(donor.data(),donor.size(),row);
        if (!data) continue;
        const auto parsed=format::parse_pcmesh(data->data,data->size);
        if (!parsed) continue;
        for (std::size_t i=0;i<parsed->meshes.size();++i) {
            const auto& mesh=parsed->meshes[i];
            if (retail_hash(mesh.name.text())!=target) continue;
            Blob out(data->data,data->data+data->size);
            write_mesh(out,*parsed,mesh,model,skeletons,row.name_hash);
            const auto verified=format::parse_pcmesh(out.data(),out.size());
            need(verified && format::decode_pcmesh_mesh(out.data(),out.size(),*verified,i),"falló la lectura de control PCMESH");
            const auto start=(donor.size()+63)/64*64;
            need(start+out.size()<=256u*1024*1024,"pack demasiado grande");
            donor.resize(start);
            donor.insert(donor.end(),out.begin(),out.end());
            set(donor,row.record_offset+4,(out.size()<<8)|2u);
            set(donor,row.record_offset+8,start-(row.payload_offset-row.payload_relative));
            need(bool(format::parse_pcpack_directory(donor.data(),donor.size())),"falló el control TL2");
            return;
        }
    }
    throw std::runtime_error("GLB: malla de destino ausente");
}
} // namespace openusm::mods
