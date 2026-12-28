#pragma once

// Test-only navigation diagnostics. No runtime registry, steering or geometry
// mutation. Each level is tested independently with explicit endpoints.
#include "format/pc_quad_routes.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <queue>
#include <vector>

namespace openusm::format::quad::probe {

using Steps = std::vector<std::size_t>;
constexpr double infinity = std::numeric_limits<double>::infinity();

inline bool finite_point(const PcWorldPoint& p) {
    return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]);
}

struct Landing {
    std::size_t source_cell = 0;
    std::size_t row = 0;
    PcWorldPoint position{};
    double squared_distance = infinity;
};

// PC 0x452470 and 0x452600 use the closest projection onto the finite
// source edge. The optional local id narrows the search only when known.
// Permission to enter a region is tested separately from projection.
inline std::optional<Landing> project(const Graph& graph, std::uint16_t source_path,
        std::uint16_t target_region, std::optional<std::uint16_t> target_path,
        const PcWorldPoint& point) {
    const auto iter = graph.paths.find(source_path);
    if (iter==graph.paths.end() || !finite_point(point)) return std::nullopt;
    const auto& path = iter->second;
    if (!detail::in_range(path.first,path.count,graph.cells.size())) return std::nullopt;
    std::optional<Landing> best;
    for (std::size_t i=0; i<path.exits.size(); ++i) {
        const auto& e = path.exits[i];
        if (e.region!=target_region || (target_path && e.path!=*target_path) ||
            e.cell>=path.count || e.edge>=4) continue;
        const std::size_t index = path.first + e.cell;
        const auto& corners = graph.cells[index].corners;
        const auto& a = corners[e.edge];
        const auto& b = corners[(e.edge+1u)%4u];
        if (!finite_point(a) || !finite_point(b)) continue;
        double numerator=0.0, denominator=0.0;
        for (std::size_t axis=0; axis<3; ++axis) {
            const double d=static_cast<double>(b[axis])-static_cast<double>(a[axis]);
            numerator+=d*(static_cast<double>(point[axis])-static_cast<double>(a[axis]));
            denominator+=d*d;
        }
        const double t=denominator>0.0 ? std::clamp(numerator/denominator,0.0,1.0) : 0.0;
        Landing result{index,i,{},0.0};
        for (std::size_t axis=0; axis<3; ++axis) {
            const double q=(1.0-t)*static_cast<double>(a[axis])+t*static_cast<double>(b[axis]);
            result.position[axis]=static_cast<float>(q);
            const double diff=q-static_cast<double>(point[axis]);
            result.squared_distance+=diff*diff;
        }
        if (!best || result.squared_distance<best->squared_distance) best=result;
    }
    return best;
}

// PC 0x55F440 and 0x55F400 perform independent scans over all records
// of the source region. Any veto wins, including one on a different row.
inline bool permits(const Graph& owner, std::uint32_t neighbor) {
    bool seen=false;
    for (const auto& part: owner.paths) {
        for (const auto& e: part.second.exits) {
            if (e.region!=neighbor) continue;
            if (e.flags&1u) return false;
            if (!(e.flags&2u)) seen=true;
        }
    }
    return seen;
}

// A test queue uses insertion order to make ties reproducible. PC chooses
// the right child on equal costs during heap repair at 0x48D5D0. Equal
// alternatives are tested for connectivity, not for bit-exact replay.
template<typename Expand, typename Weight>
Steps search(std::size_t from, std::size_t to, Expand expand, Weight weight) {
    struct Record {
        std::size_t parent=0;
        double cost=infinity;
    };
    struct QueueItem {
        std::size_t id, serial;
        double cost, total;
        bool operator<(const QueueItem& b) const noexcept {
            if (total!=b.total) return total>b.total;
            return serial>b.serial;
        }
    };
    std::map<std::size_t,Record> nodes;
    std::priority_queue<QueueItem> pending;
    nodes[from]={from,0.0};
    std::size_t ticket=0;
    pending.push({from,ticket++,0.0,0.0});
    while (!pending.empty()) {
        const auto cur=pending.top();
        pending.pop();
        if (cur.cost!=nodes.at(cur.id).cost) continue;
        if (cur.id==to) {
            Steps route;
            for (auto id=to;;id=nodes.at(id).parent) {
                route.push_back(id);
                if (id==from) break;
            }
            std::reverse(route.begin(),route.end());
            return route;
        }
        expand(cur.id,[&](std::size_t id) {
            const double step=weight(cur.id,id);
            const double next=cur.cost+step;
            if (!std::isfinite(next) || !(next>cur.cost)) return;
            const double score=next+weight(id,to);
            if (!std::isfinite(score) || next>=nodes[id].cost) return;
            nodes[id]={cur.id,next};
            pending.push({id,ticket++,next,score});
        });
    }
    return {};
}

struct Region {
    const Graph* qp=nullptr; // caller owns and retains the loaded graph
    bool unavailable=false; // PC 0x534E2B checks bit 0 of region +0x50
    std::vector<std::uint32_t> neighbors; // QP ids resolved from DSG names
};

inline Steps regions(const std::vector<Region>& loaded, std::uint32_t start, std::uint32_t goal) {
    std::map<std::size_t,const Region*> lookup;
    for (const Region& r: loaded) {
        if (r.qp && !lookup.emplace(r.qp->region,&r).second) return {};
    }
    if (!lookup.count(start) || !lookup.count(goal)) return {};
    return search(start,goal,[&](std::size_t id,auto emit) {
        const auto& r=*lookup.at(id);
        for (const auto target: r.neighbors) {
            const auto it=lookup.find(target);
            if (it!=lookup.end() && !it->second->unavailable && permits(*r.qp,target))
                emit(target);
        }
    },[](std::size_t a,std::size_t b) { return a==b ? 0.0 : 1.0; });
}

// PC 0x4527C0 and 0x452370. Same-region path links use flag bit 1.
// Both cost and estimate use distances between the centers of path boxes.
inline Steps paths(const Graph& graph,std::uint16_t start,std::uint16_t goal) {
    if (!graph.paths.count(start) || !graph.paths.count(goal)) return {};
    return search(start,goal,[&](std::size_t id,auto emit) {
        const auto& source=graph.paths.at(static_cast<std::uint16_t>(id));
        for (const auto& e: source.exits)
            if (e.region==graph.region && !(e.flags&2u) && graph.paths.count(e.path)) emit(e.path);
    },[&](std::size_t a,std::size_t b) {
        if (a==b) return 0.0;
        const auto& p=graph.paths.at(static_cast<std::uint16_t>(a));
        const auto& q=graph.paths.at(static_cast<std::uint16_t>(b));
        double sum=0.0;
        for (std::size_t axis=0; axis<3; ++axis) {
            const double diff=(static_cast<double>(p.low[axis])+static_cast<double>(p.high[axis])
                               -static_cast<double>(q.low[axis])-static_cast<double>(q.high[axis]))*0.5;
            sum+=diff*diff;
        }
        return std::isfinite(sum) ? std::max(1.0,std::sqrt(sum)) : infinity;
    });
}

// PC 0x452B50, 0x452AA0, 0x451F80. Ignore the normal axis. The same
// integer estimate is used for both cell cost and target heuristic.
inline double cell_cost(const Graph& graph,std::size_t a,std::size_t b) {
    if (a>=graph.planes.size() || a>=graph.cells.size() || b>=graph.cells.size()) return infinity;
    if (a==b) return 0.0;
    const unsigned int plane=graph.planes[a];
    const std::size_t normal=(plane==1 || plane==2) ? 0u : (plane==4 || plane==8) ? 1u : 2u;
    std::uint64_t hi=0,lo=0;
    for (std::size_t axis=0; axis<3; ++axis) {
        if (axis==normal) continue;
        double diff=0.0;
        for (std::size_t i=0; i<4; ++i) {
            diff+=static_cast<double>(graph.cells[a].corners[i][axis])
                   -static_cast<double>(graph.cells[b].corners[i][axis]);
        }
        diff=std::fabs(diff*0.25);
        // Reject unsafe conversions in corrupt or synthetic out-of-world data.
        if (!std::isfinite(diff) || diff>2147483647.0) return infinity;
        lo=hi;
        hi=static_cast<std::uint64_t>(diff);
    }
    if (lo>hi) std::swap(lo,hi);
    auto value=1007u*hi+441u*lo;
    if (hi<16u*lo) value-=40u*hi;
    return std::max(1.0,static_cast<double>((value+512u)>>10u));
}

inline Steps cells(const Graph& graph,std::uint16_t path_id,std::size_t start,std::size_t goal) {
    const auto it=graph.paths.find(path_id);
    if (it==graph.paths.end()) return {};
    const auto& path=it->second;
    if (!detail::in_range(path.first,path.count,graph.cells.size()) ||
        !path.contains(start) || !path.contains(goal)) return {};
    return search(start,goal,[&](std::size_t id,auto emit) {
        for (const auto& edge: graph.cells[id].neighbors)
            for (const auto target: edge)
                if (path.contains(target)) emit(target);
    },[&](std::size_t a,std::size_t b) { return cell_cost(graph,a,b); });
}

} // namespace openusm::format::quad::probe
