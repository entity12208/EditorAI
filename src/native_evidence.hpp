#pragma once
#include "gameplay_analysis.hpp"
#include "native_requirements.hpp"
#include <sstream>
#include <locale>
#include <iomanip>
#include <map>
#include <limits>
#include <matjson.hpp>
#include <string_view>
#include <array>
#include <vector>
#include <algorithm>
#include <cmath>

// Native evidence.
// Compact observations rebuilt from the session, not model-authored memory.
// Retains revision and invalidation flags when tool history is condensed.

namespace editorai::evidence {
struct TraceWindow {double begin=0,end=180;size_t samples=64;};
inline std::string decodeTraceWindow(matjson::Value const& args,TraceWindow& result) {
    TraceWindow parsed;
    for(auto pair:{std::pair{"time_start",&parsed.begin},std::pair{"time_end",&parsed.end}})if(args.contains(pair.first)&&!args[pair.first].isNull()) {
        auto v=args[pair.first].asDouble();if(!v||!std::isfinite(v.unwrap()))return "Trace bounds must be finite seconds.";*pair.second=v.unwrap();
    }
    if(parsed.begin<0||parsed.end<=parsed.begin||parsed.end>180)return "Trace bounds require0<=time_start<time_end<=180.";
    if(args.contains("max_samples")&&!args["max_samples"].isNull()) {
        auto v=args["max_samples"].asDouble();if(!v||!std::isfinite(v.unwrap())||v.unwrap()!=std::floor(v.unwrap())||v.unwrap()<8||v.unwrap()>128)return "max_samples must be integer8..128; default64.";
        parsed.samples=size_t(v.unwrap());
    }
    result=parsed;return {};
}
// Filter BEFORE thinning. This observation view uses the native command clock,
// not render-update times or an interpolated route. Tables are display-rounded.
template<class Session>
matjson::Value traceWindow(Session const& s,TraceWindow const& window) {
    auto out=matjson::Value::object();
    out["schema"]="editorai-focused-native-trace-v1";out["trace_revision"]=s.traceRevision;out["draft_revision"]=s.draftRevision;
    out["matches_draft_revision"]=s.traceRevision>=0&&s.traceRevision==s.draftRevision;
    out["active"]=s.traceActive;out["observed_death"]=s.traceDied;out["reset"]=s.traceReset;out["truncated"]=s.traceTruncated;
    out["damage_ignored"]=s.traceDamageIgnored;out["diagnostic_attempt"]=s.traceDiagnostic;out["replay_commands_recorded"]=s.traceReplayCommands;
    out["scope"]="Native pre-command observations in the requested window only; absolute command seconds, display-rounded positions/velocity. native_vy uses engine units, not units/second. Entry/exit and state changes are observed, not a collision mesh, intrinsic jump model or completion/quality proof. Stale/diagnostic traces cannot approve current intended gameplay.";
    out["grounded_scope"]="Native m_isOnGround may remain true in flight; compare mode and Y motion, not this flag alone.";
    out["mode_ids"]="0 cube,1 ship,2 ball,3 UFO,4 wave,5 robot,6 spider,7 swing";
    double begin=double(float(window.begin)),end=double(float(window.end));
    auto bounds=matjson::Value::array();bounds.push(begin);bounds.push(end);out["window"]=bounds;
    auto number=[](double v,double scale=1000.){return std::round(v*scale)/scale;};
    auto row=[&](auto const& p){auto r=matjson::Value::array();r.push(number(p.t,100000.));r.push(p.player);r.push(number(p.x));r.push(number(p.y));r.push(number(p.velocity,100000.));r.push(p.grounded);r.push(p.upsideDown);r.push(p.mode);r.push(number(p.size));r.push(p.held);return r;};
    auto columns=matjson::Value::array();for(auto key:{"t","player","x","y","native_vy","grounded","gravity_up","mode","size","held_before_input"})columns.push(key);out["columns"]=columns;
    std::vector<size_t> ordered,selected;size_t invalid=0;
    for(size_t i=0;i<s.playPhysicsTrace.size();++i) {
        auto const& p=s.playPhysicsTrace[i];
        if(p.player<1||p.player>2||p.mode<0||p.mode>7||!std::isfinite(p.t)||p.t<0||
           !std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.velocity)||!std::isfinite(p.size)||p.size<=0||
           std::abs(p.x)>1e9||std::abs(p.y)>1e9||std::abs(p.velocity)>1e9||p.size>1e9){++invalid;continue;}
        ordered.push_back(i);
    }
    std::stable_sort(ordered.begin(),ordered.end(),[&](size_t a,size_t b){return s.playPhysicsTrace[a].t<s.playPhysicsTrace[b].t;});
    out["invalid_samples_omitted"]=int64_t(invalid);
    auto interval=matjson::Value::array();if(!ordered.empty()){interval.push(s.playPhysicsTrace[ordered.front()].t);interval.push(s.playPhysicsTrace[ordered.back()].t);}out["observed_command_interval"]=interval;
    out["requested_start_recorded"]=!ordered.empty()&&s.playPhysicsTrace[ordered.front()].t<=begin;
    out["requested_end_reached"]=!ordered.empty()&&s.playPhysicsTrace[ordered.back()].t>=end;
    constexpr size_t none=std::numeric_limits<size_t>::max();
    std::array<size_t,2> previous{none,none},first{none,none},last{none,none};
    auto changes=matjson::Value::array();size_t changeCount=0;
    for(auto i:ordered) {
        auto const& p=s.playPhysicsTrace[i];if(p.t>end)break;size_t player=size_t(p.player-1);
        if(p.t>=begin) {
            selected.push_back(i);if(first[player]==none)first[player]=i;last[player]=i;
            if(previous[player]!=none) {
                auto const& old=s.playPhysicsTrace[previous[player]];
                auto change=[&](char const* field,auto a,auto b){if(a==b)return;++changeCount;if(changes.size()>=32)return;auto v=matjson::Value::array();v.push(number(p.t,100000.));v.push(p.player);v.push(field);v.push(a);v.push(b);v.push(number(p.x));v.push(number(p.y));changes.push(std::move(v));};
                change("mode",old.mode,p.mode);change("grounded",old.grounded,p.grounded);change("gravity_up",old.upsideDown,p.upsideDown);change("size",number(old.size),number(p.size));
            }
        }
        previous[player]=i;
    }
    out["available"]=!selected.empty();out["samples_in_window"]=int64_t(selected.size());out["state_change_columns"]="t,player,field,before,after,x,y";
    out["state_changes"]=changes;out["state_changes_omitted"]=int64_t(changeCount-changes.size());
    auto entries=matjson::Value::array(),exits=matjson::Value::array();for(size_t p=0;p<2;++p)if(first[p]!=none){entries.push(row(s.playPhysicsTrace[first[p]]));exits.push(row(s.playPhysicsTrace[last[p]]));}
    out["entry_states"]=std::move(entries);out["exit_states"]=std::move(exits);
    auto inputs=matjson::Value::array(),prior=matjson::Value::array();size_t inputCount=0;
    std::array<std::array<size_t,3>,2> latest;for(auto& p:latest)p.fill(none);
    auto inputRow=[&](auto const& e){auto r=matjson::Value::array();r.push(number(e.time,100000.));r.push(e.player);r.push(e.button);r.push(e.down);return r;};
    for(size_t i=0;i<s.playInputs.size();++i){auto const& e=s.playInputs[i];if(!std::isfinite(e.time)||e.player<1||e.player>2||e.button<1||e.button>3)continue;
        if(e.time<begin){auto& slot=latest[size_t(e.player-1)][size_t(e.button-1)];if(slot==none||s.playInputs[slot].time<=e.time)slot=i;}
        else if(e.time<=end){++inputCount;if(inputs.size()<64)inputs.push(inputRow(e));}
    }
    for(auto const& p:latest)for(auto i:p)if(i!=none)prior.push(inputRow(s.playInputs[i]));
    if(inputCount>64)inputs=matjson::Value::array(); // never thin away releases and present a different score
    out["input_columns"]="t,player,button,down";out["preceding_inputs"]=std::move(prior);out["inputs"]=std::move(inputs);
    out["input_scope"]="Delivered command excerpt, not a replacement replay score. Holds may begin before or end after the window; use retained inputs=last/plan_window to edit deliberately.";
    out["input_count"]=int64_t(inputCount);out["inputs_omitted"]=inputCount>64;
    auto events=matjson::Value::array();size_t eventCount=0;
    for(auto const& e:s.playMechanics)if(std::isfinite(e.time)&&e.time>=begin&&e.time<=end){++eventCount;if(events.size()>=32||!std::isfinite(e.x)||!std::isfinite(e.y)||std::abs(e.x)>1e9||std::abs(e.y)>1e9)continue;auto v=matjson::Value::array();v.push(number(e.time,100000.));v.push(e.player);v.push(e.name.substr(0,80));v.push(number(e.x));v.push(number(e.y));events.push(std::move(v));}
    out["mechanic_event_columns"]="t,player,event,x,y";out["mechanic_events"]=events;out["mechanic_events_omitted"]=int64_t(eventCount-events.size());
    out["mechanic_recording"]=s.traceMechanicsRecorded;out["mechanic_log_truncated"]=s.traceMechanicsTruncated;
    if(selected.empty())out["reason"]="No native pre-command samples in this window. Unobserved time is not evidence; replay far enough to cover the interaction, or inspect a reached earlier interval.";
    out["detail"]="Full physics_samples/native_mechanic_events remain in native export. Narrow the window when rows/events/inputs are omitted. Preceding inputs are last observed commands, not reconstructed initial state; human input timing is approximate.";
    size_t count=std::min(window.samples,selected.size());
    auto writeRows=[&]{auto rows=matjson::Value::array();for(size_t i=0;i<count;++i)rows.push(row(s.playPhysicsTrace[selected[count==1?0:i*(selected.size()-1)/(count-1)]]));out["samples"]=std::move(rows);out["samples_omitted"]=int64_t(selected.size()-count);};
    writeRows();while(count>8&&out.dump(matjson::NO_INDENTATION).size()>11000){count=std::max<size_t>(8,count/2);writeRows();}
    if(out.dump(matjson::NO_INDENTATION).size()>11000){out["mechanic_events"]=matjson::Value::array();out["mechanic_events_omitted"]=int64_t(eventCount);}
    if(out.dump(matjson::NO_INDENTATION).size()>11000){out["state_changes"]=matjson::Value::array();out["state_changes_omitted"]=int64_t(changeCount);}
    return out;
}
// Spatial coverage only, never a contact/activation claim. Do not diagnose an
// orb/pad approach from the nearest sample of an entirely unplayed region.
template<class Track>
bool observedAuthoredX(Track const& track,int player,double x) {
    if(!std::isfinite(x))return false;
    double low=std::numeric_limits<double>::infinity(),high=-low;
    for(auto const& p:track)if(p.player==player&&std::isfinite(p.x)){low=std::min(low,double(p.x));high=std::max(high,double(p.x));}
    return x>=low&&x<=high;
}

template<class Session>
std::string summary(Session const& s, double endpoint, bool platformer) {
    std::ostringstream out;out.imbue(std::locale::classic());
    out<<std::fixed<<std::setprecision(3);
    out<<"NATIVE OBSERVATIONS (engine-recorded; not a rating or completion certificate):\n";
    out<<"Draft revision="<<s.draftRevision<<", trace revision="<<s.traceRevision<<". ";
    if(s.playTrace.empty())return out.str()+"No recorded trajectory. Gameplay remains unverified.\n";
    bool current=s.traceRevision==s.draftRevision;
    out<<(current?"CURRENT revision":"STALE: observations do not validate current geometry/materials")<<".\n";
    out<<"Flags: active="<<s.traceActive<<", death="<<s.traceDied<<", reset="<<s.traceReset
       <<", truncated="<<s.traceTruncated<<", damage_ignored="<<s.traceDamageIgnored<<".\n";
    auto const* first=&s.playTrace.front();auto const* last=first;bool found=false;
    for(auto const& sample:s.playTrace)if(sample.player==1) {
        if(!found){first=&sample;found=true;}last=&sample;
    }
    if(found)out<<"P1 observed interval="<<first->t<<".."<<last->t<<"s, X="<<first->x<<".."<<last->x
        <<", final Y="<<last->y<<", grounded="<<last->grounded<<", mode="<<last->mode<<".\n";
    bool usable=current&&found&&!s.traceActive&&!s.traceDied&&!s.traceReset&&!s.traceTruncated&&!s.traceDamageIgnored
        &&first->t<=.1&&first->x>=-5&&first->x<=5;
    auto arrival=usable&&!platformer?gameplay::nativeEndpointTime(s.playTrace,endpoint):std::nullopt;
    if(arrival)out<<"First arrival at authored endpoint X="<<endpoint<<": "<<*arrival<<"s. Empty replay tail excluded.\n";
    else out<<"No qualifying monotonic start-to-endpoint measurement for this revision; no full-duration claim.\n";
    out<<"Mechanic event recording="<<s.traceMechanicsRecorded<<", event log truncated="<<s.traceMechanicsTruncated<<".\n";
    if(s.traceMechanicsRecorded) {
        std::map<std::string,size_t> counts;
        for(auto const& e:s.playMechanics) {
            auto name="P"+std::to_string(e.player)+" "+e.name.substr(0,80);
            if(counts.contains(name)||counts.size()<32)++counts[name];
        }
        out<<"Recorded event counts (bounded log, at most 32 event types): ";
        for(auto const& [name,count]:counts)out<<name<<"="<<count<<"; ";
        out<<"\n";
        int ordinary=0,fresh=0;
        for(auto const& event:s.playMechanics)if(replay::canonicalMechanic(event.name)=="normal jump") {
            ++ordinary;if(freshJumpPress(s,event))++fresh;
        }
        if(ordinary)out<<"Normal jumps="<<ordinary<<", associated with fresh submitted presses="<<fresh
            <<", remaining="<<ordinary-fresh<<" (held repeats or no qualifying fresh command). Fresh association is within25ms; this is not challenge, difficulty or fun evidence.\n";
        for(int player:{1,2}) {
            double low=1e7,high=-1e7;size_t count=0;
            for(auto const& event:s.playMechanics)if(event.player==player&&replay::canonicalMechanic(event.name)=="normal jump"&&std::isfinite(event.y)) {
                low=std::min(low,double(event.y));high=std::max(high,double(event.y));++count;
            }
            if(count) {
                out<<"P"<<player<<" native normal-jump takeoff center Y="<<low<<".."<<high<<" across "<<count<<" events. ";
                if(high-low<3)out<<"These observed takeoffs share one height band; raised objects alone do not prove a raised route. ";
                out<<"Use spatial event requirements to verify intended raised takeoffs; these are not apex heights or a difficulty score.\n";
            }
        }
        size_t start=s.playMechanics.size()>12?s.playMechanics.size()-12:0;
        if(start)out<<"Showing last 12 of "<<s.playMechanics.size()<<" events; earlier events remain in native trace.\n";
        for(size_t i=start;i<s.playMechanics.size();++i) {
            auto const& e=s.playMechanics[i];out<<"event t="<<e.time<<" P"<<e.player<<" "<<e.name.substr(0,80)
                <<" at ("<<e.x<<","<<e.y<<")\n";
        }
    }
    if(s.traceReplayCommands) {
        size_t start=s.playInputs.size()>12?s.playInputs.size()-12:0;
        out<<"Delivered replay commands: "<<s.playInputs.size()<<" total"<<(start?", last 12 shown":"")<<".\n";
        for(size_t i=start;i<s.playInputs.size();++i) {
            auto const& e=s.playInputs[i];out<<"input t="<<e.time<<" P"<<e.player<<" button="<<e.button<<" down="<<e.down<<"\n";
        }
    }
    out<<"Trajectory is render-update sampled. Actual timed mechanic events are distinct from screenshot inference. "
        "Missing events in this bounded summary do not prove an interaction absent. "
        "Screenshots can support art criticism, not unobserved mechanics, animation continuity, fun, stars or feature claims.\n";
    return out.str();
}
}

// Native requirement decode.
namespace editorai::evidence {
// Parse atomically. A rejected field must explain its location and leave the
// prior requirements intact, rather than encouraging the caller to drop goals.
inline bool decodeRequirements(matjson::Value const& list,
    std::vector<MechanicRequirement>& out,std::string* error=nullptr) {
    if(error)error->clear();
    auto fail=[&](std::string field,std::string why) {
        if(error)*error="native_requirements"+field+": "+why;
        return false;
    };
    if(!list.isArray()||list.size()>16)return fail("","use an array with at most16 requirements.");
    std::vector<MechanicRequirement> parsed;
    for(size_t i=0;i<list.size();++i) {
        auto const& value=list[i];auto field="["+std::to_string(i)+"]";
        if(!value.isObject())return fail(field,"each requirement must be an object.");
        constexpr std::array<std::string_view,10> keys={"event","count","player","start","end","fresh_press","x0","x1","y0","y1"};
        for(auto const& property:value)if(auto key=property.getKey();key&&std::find(keys.begin(),keys.end(),*key)==keys.end())
            return fail(field+"."+*key,"unknown field. Use event/count/player/start/end/fresh_press and optional player-center x0/x1/y0/y1 bounds; no requested condition was silently dropped.");
        auto event=value["event"].asString();
        auto canonical=event?replay::canonicalMechanic(event.unwrap()):"!unknown";
        if(canonical.empty()||canonical=="!unknown")return fail(field+".event","unknown event. Use an exact native name such as normal jump, orb activated, pad activated, UFO jump or ball gravity switch; 'jump' is not a native event name.");
        MechanicRequirement r;r.event=canonical;r.freshPress=canonical=="normal jump";
        if(value.contains("fresh_press")) {
            auto flag=value["fresh_press"].asBool();
            if(!flag)return fail(field+".fresh_press","use true or false.");
            r.freshPress=flag.unwrap();
            if(r.freshPress&&canonical!="normal jump")return fail(field+".fresh_press","true applies only to normal jump.");
        }
        if(value.contains("count")) {
            auto count=value["count"].asDouble();
            if(!count||!std::isfinite(count.unwrap())||count.unwrap()<1||count.unwrap()>512||std::floor(count.unwrap())!=count.unwrap())return fail(field+".count","use an integer in1..512; keep intended interactions and split by phrase when helpful.");
            r.count=int(count.unwrap());
        }
        if(value.contains("player")) {
            auto player=value["player"].asDouble();
            if(!player||!std::isfinite(player.unwrap())||player.unwrap()<1||player.unwrap()>2||std::floor(player.unwrap())!=player.unwrap())return fail(field+".player","use player1 or2.");
            r.player=int(player.unwrap());
        }
        for(auto const* key:{"start","end"})if(value.contains(key)) {
            auto time=value[key].asDouble();
            if(!time||!std::isfinite(time.unwrap()))return fail(field+"."+key,"use finite seconds.");
            (std::string_view(key)=="start"?r.start:r.end)=time.unwrap();
        }
        if(r.start<0||r.end<=r.start||r.end>180)return fail(field+".start/end","require0<=start<end<=180 seconds.");
        for(auto [key,slot]:{std::pair{"x0",&r.x0},std::pair{"x1",&r.x1},std::pair{"y0",&r.y0},std::pair{"y1",&r.y1}})if(value.contains(key)) {
            auto coordinate=value[key].asDouble();
            if(!coordinate||!std::isfinite(coordinate.unwrap())||std::abs(coordinate.unwrap())>1e7)
                return fail(field+"."+key,"use a finite native player-center coordinate within +/-10000000 world units.");
            *slot=coordinate.unwrap();
        }
        if(r.x0>r.x1||r.y0>r.y1)return fail(field+".bounds","require x0<=x1 and y0<=y1; coordinates refer to the player at the native event, not an object's center or jump apex.");
        parsed.push_back(std::move(r));
    }
    out=std::move(parsed);return true;
}
}
