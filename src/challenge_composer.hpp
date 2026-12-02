#pragma once
// Compile an authored rhythm into candidate challenges from ACTUAL observed arcs.
// This deliberately narrow frontend never invents a jump height or a control plan.
#include "native_requirements.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>
#include <type_traits>

namespace editorai::challenge {
struct Recipe {int jump=1,count=1;double scale=.75,offset=0;};
struct Placement {double x,y,scale;int jump;};
struct Row {int jump;double takeoff,landing,x,clearance;};
struct Result {bool ok=false;std::string error;std::vector<Placement> objects;std::vector<Row> rows;};

// Samples are native pre-command observations. Conservative swept AABB clearance
// between samples is a candidate filter, NOT exact physics or timing proof.
template<class Session>
Result compile(Session const& s,std::vector<Recipe> const& recipes,double width,double height,
               double margin=.025,double clearance=1.5) {
    Result out;
    auto fail=[&](std::string error){out.error=std::move(error);out.objects.clear();out.rows.clear();return out;};
    if(s.traceRevision!=s.draftRevision||s.traceActive||s.traceDied||s.traceReset||s.traceTruncated||
       s.traceDamageIgnored||!s.traceReplayCommands||!s.traceMechanicsRecorded||s.traceMechanicsTruncated)
        return fail("Need a finished, successful, current-revision native input replay with complete mechanic events. Replay the route rig first.");
    if(recipes.empty()||recipes.size()>512||!std::isfinite(width)||!std::isfinite(height)||width<=0||height<=0||
       width>60||height>60||!std::isfinite(margin)||margin<0||margin>.1||!std::isfinite(clearance)||clearance<1||clearance>10)
        return fail("Invalid recipes, native spike dimensions or clearance settings.");
    using Sample=typename std::decay_t<decltype(s.playPhysicsTrace)>::value_type;
    using Event=typename std::decay_t<decltype(s.playMechanics)>::value_type;
    std::vector<Sample const*> track;std::vector<Event const*> jumps;
    for(auto const& p:s.playPhysicsTrace) {
        if(p.player!=1)return fail("Dual/player2 trajectories need explicit gameplay authoring; this composer supports player1 only.");
        if(!std::isfinite(p.t)||!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.size)||
           p.mode!=0||p.upsideDown||std::abs(p.size-1)>.01)
            return fail("This composer supports upright full-size player1 cube only; retain other mechanics and author their challenges explicitly.");
        if(!track.empty()&&(p.t<=track.back()->t||p.x<=track.back()->x||p.t-track.back()->t>.06))
            return fail("Native trajectory must move monotonically forward with command-boundary sample gaps <=60ms; no interpolation across pauses or missing frames.");
        track.push_back(&p);
    }
    if(track.size()<3)return fail("Not enough native trajectory samples.");
    for(auto const& e:s.playMechanics)if(e.player==1&&replay::canonicalMechanic(e.name)=="normal jump"&&evidence::freshJumpPress(s,e))jumps.push_back(&e);
    std::set<int> selected;
    for(auto const& recipe:recipes) {
        std::string label="Jump "+std::to_string(recipe.jump)+": ";
        if(recipe.jump<1||size_t(recipe.jump)>jumps.size()||!selected.insert(recipe.jump).second)
            return fail(label+"choose a distinct 1-based fresh native normal-jump index from this replay.");
        if(recipe.count<1||recipe.count>3||!std::isfinite(recipe.scale)||recipe.scale<.5||recipe.scale>1||
           !std::isfinite(recipe.offset)||std::abs(recipe.offset)>20)
            return fail(label+"count1..3, scale0.5..1 and apex offset -20..20u are required.");
        auto const& event=*jumps[size_t(recipe.jump-1)];
        if(std::abs(event.y-105)>1)return fail(label+"takeoff must be on the native floor (cube center105). Raised/sloped routes need explicit geometry.");
        size_t start=track.size();
        // Locate takeoff by observed position, without mixing the command and
        // render clocks. The native event hook supplies the actual takeoff X/Y.
        for(size_t i=0;i+1<track.size();++i)
            if(track[i]->grounded&&!track[i+1]->grounded&&std::abs(track[i]->x-event.x)<=12)start=i;
        if(start==track.size())return fail(label+"could not bracket the native takeoff with grounded and airborne samples.");
        size_t end=start+1,apex=start;
        while(end<track.size()&&!track[end]->grounded){if(track[end]->y>track[apex]->y)apex=end;++end;}
        if(end>=track.size()||std::abs(track[start]->y-105)>1||std::abs(track[end]->y-105)>1||apex==start)
            return fail(label+"need a complete observed flight returning to the same native floor.");
        for(auto const& e:s.playMechanics)if(e.player==1&&e.x>=track[start]->x&&e.x<=track[end]->x&&
            replay::canonicalMechanic(e.name)!="normal jump")
            return fail(label+"orb/pad/portal or another mechanic occurs in this flight; do not infer an unassisted jump from it.");
        double center=track[apex]->x+recipe.offset,span=width*recipe.scale*recipe.count;
        double top=90+height*recipe.scale,minClear=1e9;
        for(int j=0;j<recipe.count;++j) {
            double x=center+(j-(recipe.count-1)/2.)*width*recipe.scale;
            bool crossed=false;
            for(size_t i=start;i<end;++i) {
                auto const& a=*track[i];auto const& b=*track[i+1];
                double speed=(b.x-a.x)/(b.t-a.t),pad=15+speed*margin;
                double lo=x-width*recipe.scale/2-pad,hi=x+width*recipe.scale/2+pad;
                if(b.x<lo||a.x>hi)continue;
                double u=std::clamp((lo-a.x)/(b.x-a.x),0.,1.),v=std::clamp((hi-a.x)/(b.x-a.x),0.,1.);
                double feet=std::min(a.y+(b.y-a.y)*u,a.y+(b.y-a.y)*v)-15;
                minClear=std::min(minClear,feet-top);crossed=true;
            }
            if(!crossed||minClear<clearance||center-span/2<=track[start]->x+15||center+span/2>=track[end]->x-15)
                return fail(label+"requested row does not fit the observed flight with the requested clearance/margin. Use fewer/smaller spikes, a different offset or revise the rhythm; nothing was applied.");
            out.objects.push_back({x,90+height*recipe.scale/2,recipe.scale,recipe.jump});
        }
        out.rows.push_back({recipe.jump,track[start]->t,track[end]->t,center,minClear});
    }
    // Different observed arcs must not accidentally author the same hazard row.
    for(size_t i=0;i<out.objects.size();++i)for(size_t j=0;j<i;++j)
        if(std::abs(out.objects[i].x-out.objects[j].x)<width*(out.objects[i].scale+out.objects[j].scale)/2-.01)
            return fail("Requested rows overlap; choose a different rhythm or distinct flights.");
    out.ok=true;return out;
}
}
