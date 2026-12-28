#pragma once
// --als-tour: a synthetic gym and the scripted drives that take a hero through
// every movement state of his ALS. NATIVE test equipment: nothing here is game
// data, the walls only have the shapes the crawl checks tell apart.
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "world/walk_controller.h"

namespace als_gym {

using openusm::world::Point;
using openusm::world::Triangle;

// One stretch of input. The stick is (right, forward) as the camera sees it;
// on a wall forward is up.
struct Keys {
    int ticks = 0;  // 1/120 s
    float right = 0, forward = 0;
    bool climb = false, jump = false, ability = false, zip = false;  // jump and zip: a press at its first tick
    bool boost = false, reel = false;
};
struct Drive {
    std::string name;
    Point at{};
    bool grounded = false;
    std::optional<Point> wall;  // the face he starts on
    Point facing{0,0,1};
    Point velocity{};
    std::vector<Keys> keys;
    std::optional<Point> look{};  // the camera's, when it is not his
};

inline void prism(std::vector<Triangle>& out, std::vector<std::array<float,2>> base, float low, float high) {
    // `base` counter-clockwise seen from above (x to the right, z up the page).
    const std::size_t n = base.size();
    const auto at = [&](std::size_t i, float y) { return Point{base[i%n][0],y,base[i%n][1]}; };
    for (std::size_t i = 0; i < n; ++i) {
        out.push_back({at(i,low),at(i,high),at(i+1,high)});
        out.push_back({at(i,low),at(i+1,high),at(i+1,low)});
        if (i < 2) continue;
        out.push_back({at(0,high),at(i,high),at(i-1,high)});
        out.push_back({at(0,low),at(i-1,low),at(i,low)});
    }
}
inline void box(std::vector<Triangle>& out, float x0, float x1, float y0, float y1, float z0, float z1) {
    prism(out,{{x0,z0},{x1,z0},{x1,z1},{x0,z1}},y0,y1);
}

// --city-wander: a value that goes back and forth step after step. True once
// five of the last twelve steps turned against the one before.
struct Tremble {
    std::optional<Point> last_step, last;
    std::array<bool,12> turned{};
    std::size_t next = 0;
    bool step(const Point& moved, float least) {
        const auto size2 = [](const Point& v) { return v[0]*v[0]+v[1]*v[1]+v[2]*v[2]; };
        const bool against = last_step && size2(moved) > least*least && size2(*last_step) > least*least &&
            moved[0]*(*last_step)[0]+moved[1]*(*last_step)[1]+moved[2]*(*last_step)[2] < 0;
        last_step = moved;
        turned[next++%turned.size()] = against;
        int count = 0;
        for (const bool t : turned) count += t;
        return count >= 5;
    }
    bool at(const Point& p, float least) {
        const Point moved = last ? Point{p[0]-(*last)[0],p[1]-(*last)[1],p[2]-(*last)[2]} : Point{};
        last = p;
        return step(moved,least);
    }
    bool turn(const Point& direction, float least) { return at(direction,least); }
};

// Every shape stands 60 m from the next one along x.
constexpr float kSpan = 60;
inline std::vector<Triangle> surface() {
    std::vector<Triangle> s;
    box(s,-100,900,-1,0,-150,150);           // the floor
    box(s,-6,6,0,30,0,12);                   // 0: a tower
    box(s,50,70,0,30,6,10);                  // 60: an inner corner of 90 degrees
    box(s,66,70,0,30,-10,6);
    prism(s,{{114,8},{120,-2.4f},{126,8}},0,30);  // 120: an edge of 60 degrees
    box(s,170,190,0,3,0,0.4f);               // 180: a fence
    box(s,236,244,0,30,0,0.4f);              // 240: a thin wall with two ends
    box(s,290,310,0,30,6,16);                // 300: an overhang
    box(s,290,310,10,12,-4,6);
    box(s,350,359.4f,0,30,-6,6);             // 360: a gap of 1.2 m
    box(s,360.6f,370,0,30,-6,6);
    prism(s,{{400,6},{440,6},{440,10},{400,10}},0,30);  // 420: an inner corner of 60 degrees
    prism(s,{{430,6},{420,-11.3f},{424,-13.6f},{436,6}},0,30);
    prism(s,{{477,0},{483,0},{487,4},{487,10},{483,14},{477,14},{473,10},{473,4}},0,30);  // 480: an octagon
    box(s,530,550,0,2,0,20);                 // 540: a step of 2 m
    box(s,590,610,0,90,0,12);                // 600: a tall tower
    box(s,650,670,0,1.6f,0,0.4f);            // 660: a low fence
    // A second row at z = 80, for the clips of narrow places: faces that end
    // between 0.4 and 1.2 m past a corner (0x91F5CC, 0x91F5E4).
    box(s,-4,4,0,30,80,80.9f);               // 0: a slab with two ends
    prism(s,{{56,80},{64,80},{63.364f,80.636f},{56.636f,80.636f}},0,30);  // 60: its ends turn 135 degrees
    box(s,110,130,0,30,80,90);               // 120: a wall between two narrow piers
    box(s,110,116,0,30,78.8f,80);
    box(s,124,130,0,30,78.8f,80);
    box(s,170,190,0,30,80,90);               // 180: a narrow ledge
    box(s,170,190,0,5,79.13f,80);
    box(s,230,250,0,3,80,80.3f);             // 240: a fence with a landing 1 m under its top
    box(s,230,250,0,2,80.3f,86);
    box(s,290,310,0,3,80,80.9f);             // 300: a fence with a narrow top
    // Low walls, 8 m apart: 0.15, 0.3, 0.45, 0.6, 0.75, 1 and 1.3 m high.
    const float heights[]{0.15f,0.3f,0.45f,0.6f,0.75f,1.0f,1.3f};
    for (int i = 0; i < 7; ++i)
        box(s,350+8.0f*static_cast<float>(i),357+8.0f*static_cast<float>(i),0,heights[i],80,80.4f);
    for (int i = 0; i < 6; ++i)               // 420: stairs, 0.25 by 0.4
        box(s,414,426,0,0.25f*static_cast<float>(i+1),80+0.4f*static_cast<float>(i),84);
    // 480, 540, 600: a wall that turns 45 degrees toward him, for 10 m, for
    // 1.4 m and for 2 m: the inner corner of 135 degrees, wide and narrow.
    const float turns[]{7.0f,1.0f,1.4f};
    for (int i = 0; i < 3; ++i) {
        const float at = 480+kSpan*static_cast<float>(i), d = turns[i];
        box(s,at-10,at,0,30,80,84);
        prism(s,{{at,80},{at+d,80-d},{at+d,84},{at,84}},0,30);
    }
    // 660: the edge of 135 degrees with a face 0.5 m wide behind it.
    prism(s,{{652,80},{660,80},{660.354f,80.354f},{660.354f,88},{652,88}},0,30);
    // A street 24 m wide between towers, to swing along: x = -400, z from 0 up.
    box(s,-600,-200,-1,0,-300,900);
    box(s,-411,-394,24,27.6f,529.5f,560);     // a platform in it, just under a swing
    for (int i = 0; i < 15; ++i) {
        const float z = 40.0f*static_cast<float>(i);
        box(s,-430,-412,0,90,z,z+32);
        box(s,-388,-370,0,90,z,z+32);
    }
    return s;
}

inline std::vector<Drive> drives() {
    std::vector<Drive> d;
    const Point north{0,0,1}, back{0,0,-1};  // the walls' faces look to -z
    const auto x = [](int i) { return kSpan*static_cast<float>(i); };
    // On foot.
    d.push_back({"stand",{30,0,-60},true,{},north,{},{{240}}});
    d.push_back({"walk_run_stop",{30,0,-60},true,{},north,{},{{180,0,0.4f},{180,0,1},{180}}});
    d.push_back({"turn_180",{30,0,-60},true,{},north,{},{{150,0,1},{150,0,-1},{120}}});
    d.push_back({"turn_90",{30,0,-60},true,{},north,{},{{150,0,1},{150,1,0},{120}}});
    // Falls off an edge (the ground is not there): how each height lands.
    for (const float height : {2.0f,8.0f,18.0f,30.0f,70.0f}) {
        const auto tag = std::to_string(static_cast<int>(height));
        d.push_back({"fall_still_"+tag,{30,height,-60},true,{},north,{},{{600}}});
        d.push_back({"fall_run_"+tag,{30,height,-60},true,{},north,{},{{600,0,1}}});
    }
    // Jumps.
    d.push_back({"jump_still",{30,0,-60},true,{},north,{},{{30},{40,0,0,false,true},{300}}});
    d.push_back({"jump_run",{30,0,-60},true,{},north,{},{{90,0,1},{40,0,1,false,true},{300,0,1}}});
    d.push_back({"double_still",{30,0,-60},true,{},north,{},{{30},{50,0,0,false,true},{40,0,0,false,true},{300}}});
    d.push_back({"double_run",{30,0,-60},true,{},north,{},{{90,0,1},{50,0,1,false,true},{40,0,1,false,true},{300,0,1}}});
    d.push_back({"air_turn_right",{30,14,-60},false,{},north,{0,0,8},{{20,0,1},{240,1,0}}});
    d.push_back({"air_turn_left",{30,14,-60},false,{},north,{0,0,8},{{20,0,1},{240,-1,0}}});
    // Onto, along and off a wall.
    const auto on = [&](const char* name, int shape, float side, float height, float z, std::vector<Keys> keys) {
        d.push_back({name,{x(shape)+side,height,z-0.4f},false,back,north,{},std::move(keys)});
    };
    d.push_back({"run_to_wall",{0,0,-8},true,{},north,{},{{420,0,1,true}}});
    d.push_back({"air_to_wall",{0,8,-5},false,{},north,{0,3,6},{{240,0,1,true}}});
    on("crawl_up",0,0,5,0,{{60,0,0,true},{100,0,0.5f,true},{120,0,0,true}});
    on("crawl_down",0,0,20,0,{{60,0,0,true},{100,0,-0.5f,true},{120,0,0,true}});
    on("crawl_right",0,0,10,0,{{60,0,0,true},{100,0.5f,0,true},{120,0,0,true}});
    on("crawl_left",0,0,10,0,{{60,0,0,true},{100,-0.5f,0,true},{120,0,0,true}});
    on("crawl_to_floor",0,0,3,0,{{60,0,0,true},{360,0,-1,true}});
    on("run_up",0,0,2,0,{{60,0,0,true},{240,0,1},{120,0,0,true}});
    on("run_right",0,-5,10,0,{{60,0,0,true},{90,1,0},{120,0,0,true}});
    on("run_left",0,5,10,0,{{60,0,0,true},{90,-1,0},{120,0,0,true}});
    on("run_up_jump",0,0,2,0,{{60,0,0,true},{150,0,1},{120,0,1,true,true}});
    on("run_right_jump",0,-5,10,0,{{60,0,0,true},{80,1,0},{120,1,0,true,true}});
    on("run_left_jump",0,5,10,0,{{60,0,0,true},{80,-1,0},{120,-1,0,true,true}});
    on("run_down",0,0,28,0,{{60,0,0,true},{160,0,-1},{120,0,0,true}});
    on("wall_jump_still",0,0,8,0,{{90,0,0,true},{200,0,0,false,true}});
    on("wall_jump_right",0,0,8,0,{{90,0,0,true},{200,1,0,false,true}});
    on("wall_jump_left",0,0,8,0,{{90,0,0,true},{200,-1,0,false,true}});
    on("wall_jump_down",0,0,15,0,{{90,0,0,true},{200,0,-1,false,true}});
    on("wall_drop",0,0,10,0,{{90,0,0,true},{240}});
    // Over the top, round the edges and into the corners.
    on("to_roof",0,0,28.5f,0,{{60,0,0,true},{300,0,1,true},{120}});
    on("edge_right",0,4.5f,10,0,{{60,0,0,true},{300,1,0,true},{120,0,0,true}});
    on("edge_left",0,-4.5f,10,0,{{60,0,0,true},{300,-1,0,true},{120,0,0,true}});
    on("edge_right_up",0,4.5f,10,0,{{60,0,0,true},{300,0.7f,0.7f,true},{120,0,0,true}});
    on("edge_right_down",0,4.5f,15,0,{{60,0,0,true},{300,0.7f,-0.7f,true},{120,0,0,true}});
    on("edge_left_up",0,-4.5f,10,0,{{60,0,0,true},{300,-0.7f,0.7f,true},{120,0,0,true}});
    on("corner_right",1,4,10,6,{{60,0,0,true},{300,1,0,true},{120,0,0,true}});
    on("corner_right_up",1,4,10,6,{{60,0,0,true},{300,0.7f,0.7f,true},{120,0,0,true}});
    on("corner_right_down",1,4,15,6,{{60,0,0,true},{300,0.7f,-0.7f,true},{120,0,0,true}});
    d.push_back({"corner_left",{x(1)+5.6f,10,3},false,Point{-1,0,0},Point{1,0,0},{},
                 {{60,0,0,true},{300,-1,0,true},{120,0,0,true}}});
    d.push_back({"corner_left_up",{x(1)+5.6f,10,3},false,Point{-1,0,0},Point{1,0,0},{},
                 {{60,0,0,true},{300,-0.7f,0.7f,true},{120,0,0,true}}});
    {   // the sharp edge: its right and left faces
        const float k = std::sqrt(6.0f*6+10.4f*10.4f);
        const Point left{-10.4f/k,0,-6/k}, right{10.4f/k,0,-6/k};
        const auto drive = [&](const char* name, const Point& n, std::vector<Keys> keys) {
            const float px = 120+(n[0] < 0 ? -2.0f : 2.0f), pz = -2.4f+2*10.4f/6;
            d.push_back({name,{px+n[0]*0.4f,10,pz+n[2]*0.4f},false,n,{-n[0],0,-n[2]},{},std::move(keys)});
        };
        drive("sharp_edge_right",left,{{60,0,0,true},{300,1,0,true},{120,0,0,true}});
        drive("sharp_edge_left",right,{{60,0,0,true},{300,-1,0,true},{120,0,0,true}});
        drive("sharp_edge_right_up",left,{{60,0,0,true},{300,0.7f,0.7f,true},{120,0,0,true}});
        drive("sharp_edge_left_up",right,{{60,0,0,true},{300,-0.7f,0.7f,true},{120,0,0,true}});
    }
    on("fence_over",3,0,1,0,{{60,0,0,true},{300,0,1,true},{120}});
    d.push_back({"low_fence",{x(11),0,-6},true,{},north,{},{{420,0,1,true}}});
    on("thin_end_right",4,2.5f,10,0,{{60,0,0,true},{300,1,0,true},{120,0,0,true}});
    on("thin_end_left",4,-2.5f,10,0,{{60,0,0,true},{300,-1,0,true},{120,0,0,true}});
    on("to_ceiling",5,0,6,6,{{6,0,0,true},{400,0,1,true},{120,0,0,true}});
    on("ceiling_hold",5,0,8,6,{{6,0,0,true},{160,0,1,true},{120,0,0,true},{240,0,-0.6f,true},{120,0,0,true}});
    on("ceiling_jump",5,0,8,6,{{6,0,0,true},{160,0,1,true},{120,0,0,true},{240,0,0,false,true}});
    d.push_back({"gap_up",{x(6)-0.2f,10,0},false,Point{1,0,0},Point{-1,0,0},{},{{60,0,0,true},{150,0,0.6f,true},{120,0,0,true}}});
    d.push_back({"gap_out_right",{x(6)-0.2f,10,0},false,Point{1,0,0},Point{-1,0,0},{},{{60,0,0,true},{400,1,0,true},{120,0,0,true}}});
    d.push_back({"gap_out_left",{x(6)-0.2f,10,0},false,Point{1,0,0},Point{-1,0,0},{},{{60,0,0,true},{400,-1,0,true},{120,0,0,true}}});
    d.push_back({"gap_top",{x(6)-0.2f,28.5f,0},false,Point{1,0,0},Point{-1,0,0},{},{{60,0,0,true},{300,0,1,true},{120}}});
    on("sharp_corner_right",7,-1,10,6,{{60,0,0,true},{400,1,0,true},{120,0,0,true}});
    on("sharp_corner_right_up",7,-1,10,6,{{60,0,0,true},{400,0.7f,0.7f,true},{120,0,0,true}});
    on("octagon_right",8,2,10,0,{{60,0,0,true},{400,1,0,true},{120,0,0,true}});
    on("octagon_left",8,-2,10,0,{{60,0,0,true},{400,-1,0,true},{120,0,0,true}});
    on("step_up",9,0,0.5f,0,{{60,0,0,true},{240,0,1,true},{120}});
    // Off a roof, running.
    d.push_back({"run_off_roof",{x(0),30,8},true,{},back,{},{{420,0,1}}});
    // The camera to either side picks the clip off a wall (param 103).
    for (const float side : {1.0f,-1.0f})
        d.push_back({side > 0 ? "wall_jump_cam_east" : "wall_jump_cam_west",{0,8,-0.4f},false,back,north,{},
                     {{90,0,0,true},{200,0,0,false,true}},Point{side,0,0}});
    on("octagon_right_up",8,2,10,0,{{60,0,0,true},{300,0.7f,0.7f,true},{120,0,0,true}});
    on("octagon_left_up",8,-2,10,0,{{60,0,0,true},{300,-0.7f,0.7f,true},{120,0,0,true}});
    // Param 103 needs a heading along the ground: off the wall while he crawls sideways.
    for (const float side : {1.0f,-1.0f})
        for (const float look : {1.0f,-1.0f})
            d.push_back({std::string("wall_side_jump")+(side > 0 ? "_right" : "_left")+(look > 0 ? "_in" : "_out"),{0,12,-0.4f},false,back,north,{},
                         {{60,0,0,true},{100,side,0,true},{200,0,0,false,true}},Point{0,0,look}});
    // The web button: to a swing from the ground, Venom's super jump.
    d.push_back({"ability_still",{30,0,-60},true,{},north,{},{{30},{60,0,0,false,false,true},{400}}});
    d.push_back({"ability_run",{30,0,-60},true,{},north,{},{{90,0,1},{60,0,1,false,false,true},{400,0,1}}});
    on("ability_wall",0,0,8,0,{{90,0,0,true},{60,0,0,true,false,true},{400,0,0,true}});
    on("ability_wall_up",0,0,2,0,{{60,0,0,true},{60,0,1,true},{90,0,1,false,false,true},{370,0,1,true}});
    on("ability_wall_regrab",0,0,2,0,{{60,0,0,true},{60,0,1,true},{84,0,1,false,false,true},{300,0,1,true}});
    // Webs: facing along the tower, flying every way (param 13 is the angle
    // between his velocity and the anchor).
    for (int i = 0; i < 8; ++i) {
        const float a = static_cast<float>(i)*0.785398f;
        d.push_back({"swing_from_"+std::to_string(i*45),{0,24,-14},false,{},{1,0,0},{8*std::sin(a),0,8*std::cos(a)},
                     {{12},{200,0,0,false,false,true},{200}}});
    }
    d.push_back({"swing_low",{0,9,-14},false,{},{1,0,0},{8,0,0},{{12},{260,0,1,false,false,true},{200,0,1}}});
    d.push_back({"zip_wall",{0,0,-15},true,{},north,{},{{60},{300,0,1,true,false,false,true}}});
    d.push_back({"zip_air_wall",{0,10,-15},false,{},north,{},{{10},{300,0,1,true,false,false,true}}});
    d.push_back({"wall_run",{x(10),0,-15},true,{},north,{},{{60},{106,0,1,true,false,false,true},{500,0,1}}});
    // Button 1 held through it: past 0.12 s it becomes a crawl (0x44B8D1).
    d.push_back({"wall_run_held",{x(10),0,-15},true,{},north,{},{{60},{600,0,1,true,false,false,true}}});
    d.push_back({"wall_run_stop",{x(10),0,-15},true,{},north,{},{{60},{106,0,1,true,false,false,true},{40,0,1},{240}}});
    for (const float side : {0.0f,1.0f,-1.0f})
        d.push_back({side > 0 ? "wall_run_jump_right" : side < 0 ? "wall_run_jump_left" : "wall_run_jump",{x(10),0,-15},true,{},north,{},
                     {{60},{106,0,1,true,false,false,true},{40,0,1},{200,side,0,false,true}}});
    // Steered while he runs up: the side jumps (param 18).
    for (const float side : {1.0f,-1.0f})
        d.push_back({side > 0 ? "wall_run_side_jump_right" : "wall_run_side_jump_left",{x(10),0,-15},true,{},north,{},
                     {{60},{106,0,1,true,false,false,true},{20,0,1},{40,side,0.6f},{200,side,0.6f,false,true}}});
    // Narrow places.
    for (const bool right : {true,false}) {
        const float s = right ? 1.0f : -1.0f;
        const std::string tag = right ? "_right" : "_left";
        for (const float rise : {0.0f,0.7f,-0.7f}) {
            const auto name = tag+(rise > 0 ? "_up" : rise < 0 ? "_down" : "");
            const float along = rise != 0 ? 0.7f*s : s;
            on(("slab_end"+name).c_str(),0,2.5f*s,12,80,{{60,0,0,true},{300,along,rise,true},{120,0,0,true},{90,0,0.4f,true},{60,0,0,true}});
            on(("slab_sharp"+name).c_str(),1,2.5f*s,12,80,{{60,0,0,true},{300,along,rise,true},{120,0,0,true}});
            on(("pier"+name).c_str(),2,2.5f*s,12,80,{{60,0,0,true},{300,along,rise,true},{120,0,0,true}});
        }
    }
    for (const float rise : {0.0f,0.8f,-0.8f}) {  // param 8 past 30 degrees either way
        const std::string name = rise > 0 ? "_up" : rise < 0 ? "_down" : "";
        const float along = rise != 0 ? 0.5f : 1.0f;
        for (int i = 0; i < 3; ++i)
            on(("obtuse_"+std::to_string(i)+name).c_str(),8+i,-2.5f,12,80,{{60,0,0,true},{300,along,rise,true},{120,0,0,true}});
        on(("narrow_edge"+name).c_str(),11,-2.5f,12,80,{{60,0,0,true},{300,along,rise,true},{120,0,0,true}});
    }
    on("ledge_down",3,0,8,80,{{60,0,0,true},{360,0,-1,true},{120}});
    on("hop_fence",4,0,1,80,{{60,0,0,true},{300,0,1,true},{240}});
    on("narrow_top",5,0,1,80,{{60,0,0,true},{300,0,1,true},{240}});
    for (int i = 0; i < 7; ++i)
        d.push_back({"low_wall_"+std::to_string(i),{353.5f+8.0f*static_cast<float>(i),0,74},true,{},north,{},{{30},{300,0,1}}});
    d.push_back({"stairs",{x(7),0,74},true,{},north,{},{{30},{240,0,1},{240,0,-1}}});
    // Particular moments.
    d.push_back({"air_turn_long_right",{30,60,-60},false,{},north,{0,0,8},{{20,0,1},{60,1,0},{60,0,-1},{60,-1,0},{200}}});
    d.push_back({"air_turn_long_left",{30,60,-60},false,{},north,{0,0,8},{{20,0,1},{60,-1,0},{60,0,-1},{60,1,0},{200}}});
    on("wall_jump_heading_down",0,0,20,0,{{60,0,0,true},{120,0,-1,true},{200,0,0,false,true}});
    on("wall_jump_heading_up",0,0,5,0,{{60,0,0,true},{120,0,1,true},{60,0,1,false,true},{200,0,1,false,true}});
    on("ability_wall_edge",0,0,25,0,{{60,0,0,true},{40,0,1,true},{60,0,1,true,false,true},{400,0,1}});
    on("jump_then_zip",0,0,15,0,{{60,0,0,true},{60,0,1,true},{30,0,-1,false,true},{300,0,1,true,false,false,true}});
    d.push_back({"wall_run_slow_stop",{x(10),0,-15},true,{},north,{},{{60},{106,0,1,true,false,false,true},{60,0.5f,0.1f},{200}}});
    for (const int held : {60,90,120,150,180,210})
        for (const float height : {24.0f,14.0f})
            d.push_back({"swing_exit_"+std::to_string(held)+(height > 20 ? "_high" : "_low"),{0,height,-14},false,{},{1,0,0},{8,0,0},
                         {{12},{held,0,1,false,false,true},{20,0,1},{30,0,1,false,true},{250,0,1}}});
    // In the street: every way of entering a swing, of leaving it, and what the
    // walls and the two web buttons do on the way.
    for (int i = 0; i < 12; ++i) {
        const float a = static_cast<float>(i)*0.523599f;
        d.push_back({"street_from_"+std::to_string(i*30),{-400,40,100},false,{},north,{10*std::sin(a),0,10*std::cos(a)},
                     {{12},{250,0,1,false,false,true},{250,0,1}}});
    }
    for (int held = 60; held <= 360; held += 25)
        d.push_back({"street_exit_"+std::to_string(held),{-400,40,100},false,{},north,{0,0,14},{{12},{held,0,1,false,false,true},{260,0,1}}});
    d.push_back({"street_reel",{-400,40,100},false,{},north,{0,0,10},
                 {{12},{80,0,1,false,false,true},{170,0,1,false,false,true,false,false,true},{120,0,1,false,false,true},{240,0,1}}});
    d.push_back({"street_boost",{-400,40,100},false,{},north,{0,0,10},{{12},{130,0,1,false,false,true},{200,0,1,false,false,true,false,true},{240,0,1}}});
    for (const float s : {1.0f,-1.0f})
        d.push_back({s > 0 ? "street_wall_right" : "street_wall_left",{-400,40,100},false,{},north,{0,0,14},
                     {{12},{40,0,1,false,false,true},{500,s,0.4f,false,false,true},{240}}});
    for (const float s : {1.0f,-1.0f})
        d.push_back({s > 0 ? "street_hang_right" : "street_hang_left",{-400+10.5f*s,30,110},false,{},north,{0,0,1},
                     {{12},{2000,0,0,false,false,true},{120,-s,0,false,false,true},{240}}});
    d.push_back({"street_long",{-400,40,20},false,{},north,{0,0,14},
                 {{12},{150,0,1,false,false,true},{60,0,1},{200,0,1,false,false,true},{60,0,1},{200,0,1,false,false,true},{60,0,1},
                  {200,0,1,false,false,true},{60,0,1},{200,0,1,false,false,true},{60,0,1}}});
    for (const float s : {1.0f,-1.0f}) {
        const std::string tag = s > 0 ? "_right" : "_left";
        on(("slab_pause"+tag).c_str(),0,2.5f*s,12,80,{{60,0,0,true},{100,s,0,true},{150,0,0,true},{200,s,0,true},{120,0,0,true}});
        for (const float rise : {0.7f,-0.7f})
            on(("slab_back"+tag+(rise > 0 ? "_up" : "_down")).c_str(),1,2.5f*s,12,80,{{60,0,0,true},{200,s,0,true},{260,0.7f*s,rise,true},{120,0,0,true}});
    }
    // Letting go of a wall just over the ground, still and pushing.
    on("low_drop_still",0,0,1.2f,0,{{60,0,0,true},{300}});
    on("low_drop_run",0,0,1.2f,0,{{60,0,0,true},{300,0,-1}});
    on("low_drop_fall",0,0,3,0,{{60,0,0,true},{300,0,-1}});
    d.push_back({"wall_run_creep",{x(10),0,-15},true,{},north,{},{{60},{106,0,1,true,false,false,true},{6,0,1},{300,0,-1}}});
    // The low point of a swing meets the platform, with a neutral stick.
    d.push_back({"swing_touch_ground_still",{-400,40,500},false,{},north,{0,0,14},{{12},{300,0,0,false,false,true},{200}}});
    // Under the web until it lets him go by itself, the button still down.
    d.push_back({"street_held",{-400,40,100},false,{},north,{0,0,4},{{12},{900,0,0,false,false,true},{200}}});
    // Out of a swing with a somersault, then the double jump off it.
    for (const int held : {120,150,180})
        d.push_back({"street_double_"+std::to_string(held),{-400,40,100},false,{},north,{0,0,14},{{12},{held,0,1,false,false,true},{12,0,1},{30,0,1,false,true},{250,0,1}}});
    d.push_back({"swing_touch_ground",{-25,3,-14},false,{},{1,0,0},{14,0,0},{{12},{300,0,1,false,false,true},{200,0,1}}});
    for (const float s : {1.0f,-1.0f})
        d.push_back({s > 0 ? "swing_into_wall_right" : "swing_into_wall_left",{-20,26,s > 0 ? -5.0f : 17.0f},false,{},{1,0,0},{12,0,0},
                     {{12},{60,0,1,false,false,true},{240,s > 0 ? -1.0f : 1.0f,0.3f,false,false,true},{300,0,0,false,false,true}}});
    on("zip_crawl",0,0,4,0,{{60,0,0,true},{300,0,1,true,false,false,true}});
    // Up to the ceiling and again along it, before the clip that lands him ends.
    for (const int wait : {5,20,60}) {
        on(("zip_ceiling_"+std::to_string(wait)).c_str(),5,0,2,6,
           {{60,0,0,true},{70,0,1,true,false,false,true},{wait,0,1,true},{300,0,1,true,false,false,true}});
    }
    return d;
}

}  // namespace als_gym
