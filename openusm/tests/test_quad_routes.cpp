#include "quad_route_probe.h"

#include "core/file_system.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace openusm;
using namespace openusm::format;
namespace nav=::openusm::format::quad;
namespace probe=::openusm::format::quad::probe;
using Image=std::vector<std::uint8_t>;

void put_word(Image& d,std::size_t at,std::uint16_t v) {
    d.at(at)=static_cast<std::uint8_t>(v&255u);
    d.at(at+1)=static_cast<std::uint8_t>(v>>8);
}
void put_dword(Image& d,std::size_t at,std::uint32_t v) {
    put_word(d,at,static_cast<std::uint16_t>(v&65535u));
    put_word(d,at+2,static_cast<std::uint16_t>(v>>16));
}
void put_real(Image& d,std::size_t at,float v) {
    std::uint32_t bits=0;
    std::memcpy(&bits,&v,sizeof(bits));
    put_dword(d,at,bits);
}
constexpr std::size_t path_a=4+0x40, path_b=path_a+0x34;
constexpr std::size_t cells_at=path_b+0x34, exit_a=cells_at+3*0x50;
constexpr std::size_t exit_b=exit_a+12, links_at=exit_b+12;

Image three_cells() {
    Image d(links_at+8,0);
    put_dword(d,0,10);
    std::memcpy(d.data()+4,"RGNPTHS",8);
    put_dword(d,4+0x0c,42);
    put_dword(d,4+0x14,2);
    put_dword(d,4+0x30,3);
    put_dword(d,4+0x34,2);
    put_dword(d,4+0x38,2);
    for (const auto row: {path_a,path_b}) {
        put_word(d,row+0x1c,42);
        put_word(d,row+0x1e,row==path_a ? 1u : 2u);
        put_dword(d,row+0x20,row==path_a ? 0u : 12u);
        put_dword(d,row+0x24,row==path_a ? 0u : 2u*0x50u);
        put_word(d,row+0x28,1);
        put_word(d,row+0x2a,row==path_a ? 2u : 1u);
        put_real(d,row,row==path_a ? 0.0f : 4.0f);
        put_real(d,row+12,row==path_a ? 3.0f : 5.0f);
        put_real(d,row+20,1.0f);
    }
    for (std::size_t i=0; i<3; ++i) {
        const std::size_t at=cells_at+i*0x50;
        const float x=static_cast<float>(i)*2.0f;
        for (std::size_t corner=0; corner<4; ++corner) {
            put_real(d,at+corner*12,x+((corner==1 || corner==2)? 1.0f : 0.0f));
            put_real(d,at+corner*12+8,corner>=2 ? 1.0f : 0.0f);
        }
        d[at+0x4c]=4;
        if (i<2) {
            put_dword(d,at+0x30,static_cast<std::uint32_t>(i*4u));
            d[at+0x40]=1;
        }
    }
    put_word(d,exit_a,42);
    put_word(d,exit_a+2,2);
    put_word(d,exit_a+4,1);
    put_word(d,exit_a+6,1);
    put_word(d,exit_b,43);
    put_word(d,exit_b+2,7);
    put_dword(d,links_at,1);
    put_dword(d,links_at+4,0);
    return d;
}

void check_chain(const nav::Graph& graph,const probe::Steps& chain,
                 std::size_t start,std::size_t goal) {
    CHECK(!chain.empty());
    CHECK_EQ(chain.front(),start);
    CHECK_EQ(chain.back(),goal);
    for (std::size_t i=1; i<chain.size(); ++i) {
        const auto& neighbors=graph.cells.at(chain[i-1]).neighbors;
        bool found=false;
        for (const auto& side: neighbors)
            if (std::find(side.begin(),side.end(),chain[i])!=side.end()) found=true;
        CHECK(found);
    }
}

OPENUSM_TEST(QuadRoute, metadata_cells_and_projections) {
    const Image d=three_cells();
    const auto parsed=nav::read(d.data(),d.size());
    CHECK_OK(parsed,"synthetic QP");
    const auto& q=*parsed;
    CHECK_EQ(q.region,42u);
    CHECK_EQ(q.cells.size(),std::size_t{3});
    CHECK_EQ(q.paths.size(),std::size_t{2});
    CHECK_EQ(q.paths.at(2).first,std::size_t{2});
    CHECK_EQ(q.skipped_paths+q.skipped_exits,std::size_t{0});
    CHECK_EQ(probe::cell_cost(q,0,1),2.0);
    check_chain(q,probe::cells(q,1,0,1),0,1);
    CHECK(probe::cells(q,1,0,2).empty());
    CHECK(probe::cells(q,1,1,1)==probe::Steps{1});
    CHECK((probe::paths(q,1,2)==probe::Steps{1,2}));
    CHECK(probe::paths(q,2,1).empty());
    const auto hit=probe::project(q,1,42,2,{5.0f,0.5f,0.25f});
    CHECK(hit);
    CHECK_EQ(hit->source_cell,std::size_t{1});
    CHECK_EQ(hit->position[0],3.0f);
    CHECK_EQ(hit->position[2],0.25f);
    const auto clamp=probe::project(q,2,43,std::nullopt,{8.0f,0.0f,0.0f});
    CHECK(clamp);
    CHECK_EQ(clamp->source_cell,std::size_t{2});
    CHECK_EQ(clamp->position[0],5.0f);
    CHECK(!probe::project(q,2,43,8,{}));
    CHECK(!probe::project(q,2,43,7,{std::numeric_limits<float>::quiet_NaN(),0.0f,0.0f}));
}

OPENUSM_TEST(QuadRoute, damaged_metadata_is_ignored_without_breaking_cells) {
    for (const auto value: {0x00000001u,0xfffffff0u}) {
        auto d=three_cells();
        put_dword(d,path_a+0x20,value);
        CHECK_OK(parse_pc_quad_paths(d.data(),d.size()),"ordinary reader still works");
        const auto q=nav::read(d.data(),d.size());
        CHECK_OK(q,"only one path has an invalid offset");
        CHECK_EQ(q->cells.size(),std::size_t{3});
        CHECK_EQ(q->skipped_paths,std::size_t{1});
        CHECK_EQ(q->paths.count(1),std::size_t{0});
        CHECK_EQ(q->paths.count(2),std::size_t{1});
    }
    for (const auto at: {exit_a+4,exit_a+6}) {
        auto d=three_cells();
        put_word(d,at,4);
        const auto q=nav::read(d.data(),d.size());
        CHECK_OK(q,"invalid exit");
        CHECK_EQ(q->skipped_exits,std::size_t{1});
        CHECK_EQ(q->paths.size(),std::size_t{2});
        CHECK(q->paths.at(1).exits.empty());
        check_chain(*q,probe::cells(*q,1,0,1),0,1);
    }
    auto d=three_cells();
    put_dword(d,path_b+0x24,0);
    const auto overlap=nav::read(d.data(),d.size());
    CHECK_OK(overlap,"overlap");
    CHECK_EQ(overlap->skipped_paths,std::size_t{1});
    d=three_cells();
    put_word(d,path_b+0x1e,1);
    const auto duplicate=nav::read(d.data(),d.size());
    CHECK_OK(duplicate,"ambiguous ids");
    CHECK_EQ(duplicate->skipped_paths,std::size_t{2});
    CHECK_EQ(duplicate->cells.size(),std::size_t{3});
    CHECK(!nav::read(d.data(),d.size()-1));
    CHECK(!nav::read(nullptr,0));
    const Image empty{18,0,0,0};
    const auto absent=nav::read(empty.data(),empty.size());
    CHECK_OK(absent,"empty tag 18");
    CHECK(absent->cells.empty() && absent->paths.empty());
}

OPENUSM_TEST(QuadRoute, region_flags_and_independent_neighbor_lists) {
    auto d=three_cells();
    auto r=nav::read(d.data(),d.size());
    CHECK_OK(r,"source graph");
    auto second=*r;
    second.region=43;
    auto third=*r;
    third.region=44;
    auto& exits=second.paths.at(2).exits;
    exits.at(0).region=44;
    std::vector<probe::Region> loaded{{&*r,false,{43,44}},{&second,false,{44}},{&third,false,{}}};
    CHECK((probe::regions(loaded,42,44)==probe::Steps{42,43,44}));
    CHECK(probe::regions(loaded,44,42).empty());
    loaded[1].unavailable=true;
    CHECK(probe::regions(loaded,42,44).empty());
    loaded[1].unavailable=false;
    exits.at(0).flags=2;
    CHECK(probe::regions(loaded,42,44).empty());
    auto copy=exits.at(0);
    copy.flags=0;
    exits.push_back(copy);
    CHECK_EQ(probe::regions(loaded,42,44).size(),std::size_t{3});
    exits.at(0).flags=1;
    CHECK(probe::regions(loaded,42,44).empty());
    exits.at(0).flags=0;
    loaded[1].neighbors.clear();
    CHECK(probe::regions(loaded,42,44).empty());
    loaded.push_back({&third,false,{}});
    CHECK(probe::regions(loaded,42,43).empty());
}

Image payload(const std::string& root,const std::string& name,std::uint32_t kind) {
    const auto pack=fs::read_file(root+"/"+name+".PCPACK");
    CHECK_OK(pack,name);
    const auto dir=parse_pcpack_directory(pack->data(),pack->size());
    CHECK_OK(dir,name);
    for (const auto& row: dir->generic_entries) {
        if (row.key_type!=kind || !row.payload_size) continue;
        const auto view=pcpack_payload_view(pack->data(),pack->size(),row);
        CHECK_OK(view,name);
        return Image(view->data,view->data+view->size);
    }
    FAIL_AT(std::string("missing row in ")+name);
    return {};
}

nav::Graph read_graph(const std::string& root,const std::string& name) {
    const auto data=payload(root,name,13);
    auto q=nav::read(data.data(),data.size());
    CHECK_OK(q,name);
    CHECK_EQ(q->skipped_paths+q->skipped_exits,std::size_t{0});
    return std::move(*q);
}

OPENUSM_TEST(QuadRouteCorpus, region_boundary_and_cell_connectivity) {
    const char* root=std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("provide OPENUSM_CORPUS with the PC packs");
    const auto bytes=payload(root,"CITY_ARENA",45);
    const auto districts=parse_pc_district_graph(bytes.data(),bytes.size());
    CHECK_OK(districts,"CITY_ARENA");
    const auto eh=read_graph(root,"EH"),fg=read_graph(root,"FG");
    CHECK_EQ(districts->at(114).name,"EH");
    CHECK_EQ(districts->at(119).name,"FG");
    const auto& edges=districts->at(114).neighbors;
    CHECK(std::find(edges.begin(),edges.end(),119u)!=edges.end());
    CHECK_EQ(eh.region,70u);
    CHECK_EQ(fg.region,85u);
    const auto xy=probe::project(eh,1,85,1,{-75.0f,1.0f,-900.0f});
    const auto yx=probe::project(fg,1,70,1,{-75.0f,1.0f,-900.0f});
    CHECK(xy && yx);
    CHECK_EQ(xy->row,std::size_t{8});
    CHECK_EQ(yx->row,std::size_t{0});
    // The EH path starts after 15 cells owned by other paths. Its exit
    // names cell 1 locally while the projection returns the global index.
    CHECK_EQ(eh.paths.at(1).first,std::size_t{15});
    CHECK_EQ(eh.paths.at(1).exits.at(xy->row).cell,1u);
    CHECK_EQ(xy->source_cell,std::size_t{16});
    CHECK_EQ(yx->source_cell,std::size_t{0});
    CHECK(xy->position==yx->position);
    CHECK_EQ(xy->position[0],-75.0f);
    CHECK_EQ(xy->position[2],-900.0f);
    const std::vector<probe::Region> loaded{{&eh,false,{fg.region}},{&fg,false,{eh.region}}};
    CHECK((probe::regions(loaded,70,85)==probe::Steps{70,85}));
    const auto kg=read_graph(root,"KG"),variant=read_graph(root,"KG_V1");
    CHECK_EQ(kg.region,162u);
    CHECK_EQ(variant.region,kg.region);
    CHECK_EQ(kg.paths.at(1).exits.size(),std::size_t{31});
    CHECK(probe::permits(kg,161));
    CHECK(!probe::permits(variant,161));
    check_chain(kg,probe::cells(kg,1,23,81),23,81);
    const auto kf=read_graph(root,"KF");
    const auto k=probe::project(kg,1,161,1,{200.0f,1.0f,135.0f});
    const auto f=probe::project(kf,1,162,1,{200.0f,1.0f,135.0f});
    CHECK(k && f);
    CHECK_EQ(k->source_cell,std::size_t{81});
    CHECK_EQ(f->source_cell,std::size_t{57});
    for (std::size_t i=0; i<3; ++i)
        CHECK(std::fabs(k->position[i]-f->position[i])<0.0003f);
    const auto fl=read_graph(root,"FL");
    CHECK_EQ(fl.paths.size(),std::size_t{6});
    CHECK((probe::paths(fl,1,2)==probe::Steps{1,2}));
}

} // namespace
