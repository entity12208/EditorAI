#pragma once
#include <matjson.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include <map>
#include <optional>
#include <utility>
#include "replay_input.hpp"

// Gameplay plan.
namespace editorai::gameplay {
// Path-conditioned authoring context: actual command-clock observations, never
// a reconstructed trajectory or a completion certificate. Keep time order even
// when X reverses, and keep the two players' states separate.
template<class Session>
matjson::Value nativeRouteContext(Session const& session,
    std::optional<std::pair<double,double>> region = {}) {
    auto out=matjson::Value::object();
    out["schema"]="editorai-route-context-v1";
    out["trace_revision"]=session.traceRevision;out["draft_revision"]=session.draftRevision;
    out["revision_matches_draft"]=session.traceRevision>=0&&session.traceRevision==session.draftRevision;
    out["active"]=session.traceActive;out["observed_death"]=session.traceDied;
    out["reset"]=session.traceReset;out["truncated"]=session.traceTruncated;
    out["damage_ignored"]=session.traceDamageIgnored;out["diagnostic"]=session.traceDiagnostic;
    out["replay_commands_recorded"]=session.traceReplayCommands;
    out["qualification"]="Observed states only; not full completion, collision clearance, timing tolerance, fun or feature quality. Re-test after edits. Native velocity uses engine units, not units/second. held_before_input is the state BEFORE this command step. Speed, camera and trigger history are not reconstructed here.";
    out["mode_ids"]="0 cube,1 ship,2 ball,3 UFO,4 wave,5 robot,6 spider,7 swing";
    auto unavailable=[&](char const* why){out["available"]=false;out["reason"]=why;return out;};
    if(!out["revision_matches_draft"].asBool().unwrapOr(false))return unavailable("No trajectory for the current saved draft revision; stale anchors and controls omitted.");
    if(session.playPhysicsTrace.empty())return unavailable("No pre-command native trajectory. Stage and run deliberate controls first.");
    if(region&&(!std::isfinite(region->first)||!std::isfinite(region->second)||region->first>=region->second))return unavailable("Invalid authoring region.");
    using Sample=typename Session::PlaySample;
    std::array<std::vector<Sample const*>,2> players;
    for(auto const& s:session.playPhysicsTrace) {
        if(s.player<1||s.player>2||!std::isfinite(s.t)||s.t<0||!std::isfinite(s.x)||!std::isfinite(s.y)||
            !std::isfinite(s.velocity)||!std::isfinite(s.size)||s.size<=0||s.mode<0||s.mode>7)
            return unavailable("Invalid native sample; anchors omitted rather than guessing.");
        auto& track=players[size_t(s.player-1)];
        if(!track.empty()&&s.t<track.back()->t)return unavailable("Native time regressed; discontinuous anchors omitted.");
        track.push_back(&s);
    }
    // Plan time expresses creative progress. X is deliberately never used as
    // a proxy for time: speed portals, reverse and platformer invalidate that.
    auto const& phrases=session.gameplayPlan["phrases"];
    double planned=0,cursor=0;bool validPlan=phrases.isArray()&&phrases.size()>0&&phrases.size()<=48;
    if(validPlan)for(auto const& p:phrases) {
        auto a=p["start"].asDouble(),b=p["end"].asDouble();
        if(!a||!b||!std::isfinite(a.unwrap())||!std::isfinite(b.unwrap())||
            std::abs(a.unwrap()-cursor)>.001||b.unwrap()<=a.unwrap()||b.unwrap()>180){validPlan=false;break;}
        cursor=b.unwrap();
    }
    if(validPlan){planned=cursor;out["planned_duration_s"]=planned;}
    auto state=[&](Sample const& s){
        auto p=matjson::Value::object();p["t"]=s.t;p["x"]=s.x;p["y"]=s.y;
        p["native_vy"]=s.velocity;p["grounded"]=s.grounded;p["gravity_up"]=s.upsideDown;
        p["mode"]=s.mode;p["size"]=s.size;p["held_before_input"]=s.held;
        if(planned>0){
            double fraction=double(s.t)/planned; // may exceed 1; not completion
            if(std::isfinite(fraction))p["planned_time_fraction"]=fraction;
            for(size_t i=0;i<phrases.size();++i) {
                double a=phrases[i]["start"].asDouble().unwrapOr(0),b=phrases[i]["end"].asDouble().unwrapOr(0);
                if(s.t>=a&&(s.t<b||(i+1==phrases.size()&&s.t==b))){p["phrase_index"]=int(i);break;}
            }
        }
        return p;
    };
    auto anchors=[&](auto const& track,size_t limit){
        auto list=matjson::Value::array();size_t count=std::min(limit,track.size());
        for(size_t i=0;i<count;++i)list.push(state(*track[count==1?0:i*(track.size()-1)/(count-1)]));
        return list;
    };
    auto tracks=matjson::Value::array();
    for(size_t player=0;player<players.size();++player) {
        auto const& track=players[player];if(track.empty())continue;
        auto p=matjson::Value::object();p["player"]=int(player+1);p["sample_count"]=int64_t(track.size());
        p["entry"]=state(*track.front());p["exit"]=state(*track.back());
        p["anchors"]=anchors(track,8);p["anchors_are_sparse"]=track.size()>8;
        auto transitions=matjson::Value::array();size_t changes=0;
        for(size_t i=1;i<track.size();++i) {
            auto const& a=*track[i-1];auto const& b=*track[i];
            if(a.mode!=b.mode||a.upsideDown!=b.upsideDown||a.size!=b.size){
                ++changes;if(transitions.size()<12){auto event=matjson::Value::object();event["before"]=state(a);event["after"]=state(b);transitions.push(std::move(event));}
            }
        }
        p["state_transitions"]=std::move(transitions);p["state_transition_count"]=int64_t(changes);
        p["state_transitions_truncated"]=changes>12;
        if(region){
            std::vector<Sample const*> local;int visits=0;bool wasInside=false;
            for(auto const* s:track){bool inside=s->x>=region->first&&s->x<=region->second;if(inside){local.push_back(s);if(!wasInside)++visits;}wasInside=inside;}
            p["region_anchors"]=anchors(local,6);p["region_visits"]=visits;
            p["region_sample_count"]=int64_t(local.size());
        }
        tracks.push(std::move(p));
    }
    if(region){out["region_x0"]=region->first;out["region_x1"]=region->second;}
    out["players"]=std::move(tracks);out["available"]=true;
    // Never thin a replay score: dropping a release changes all later input.
    out["input_change_count"]=int64_t(session.playInputs.size());
    bool validInputs=true;double last=0;
    for(auto const& e:session.playInputs){if(!std::isfinite(e.time)||e.time<last||e.player<1||e.player>2||e.button<1||e.button>3){validInputs=false;break;}last=e.time;}
    out["inputs_omitted"]=!validInputs||session.playInputs.size()>24;
    if(validInputs&&session.playInputs.size()<=24){auto inputs=matjson::Value::array();for(auto const& e:session.playInputs){auto i=matjson::Value::object();i["time"]=e.time;i["player"]=e.player;i["button"]=e.button;i["down"]=e.down;inputs.push(std::move(i));}out["delivered_inputs"]=std::move(inputs);}
    out["detail_tool"]="get_playtest_trace; use raw exported physics_samples for detailed fitting, and the stored full replay score for inputs=last. Sparse anchors are not a safe corridor or interpolation model.";
    return out;
}

// Numeric cadence is enforced by reviewPlan, separately from conceptual style.
// Keep it out of the critic's source so it cannot substitute arithmetic for design.
inline matjson::Value stylePlanSource(matjson::Value const& plan) {
    auto copy=plan;
    if(copy.isObject()&&copy["phrases"].isArray())for(auto& phrase:copy["phrases"])if(phrase.isObject()) {
        phrase.erase("min_presses");phrase.erase("max_idle");
    }
    return copy;
}
inline constexpr std::array<const char*,8> modeNames{"cube","ship","ball","ufo","wave","robot","spider","swing"};
inline int modeIndex(std::string const& name) {
    auto it=std::find(modeNames.begin(),modeNames.end(),name);
    return it==modeNames.end()?-1:int(it-modeNames.begin());
}
inline std::string inputIdentity(matjson::Value const& list) {
    // Stable across launches, optional fields and float/double JSON spelling.
    // Native replay timestamps are float; preserve exactly that representable schedule.
    // This is not a security signature.
    uint64_t hash=14695981039346656037ull;
    if(list.isArray())for(auto const& e:list) {
        auto key=matjson::Value::array();key.push(double(float(e["time"].asDouble().unwrapOr(-1))));key.push(e["player"].asInt().unwrapOr(1));key.push(e["button"].asInt().unwrapOr(1));key.push(e["down"]);
        for(unsigned char c:key.dump()){hash^=c;hash*=1099511628211ull;}
    }
    return std::to_string(hash);
}
inline bool planText(matjson::Value const& v,char const* key,size_t maximum=600) {
    auto text=v[key].asString();return text&&text.unwrap().size()<=maximum&&text.unwrap().find_first_not_of(" \t\r\n")!=std::string::npos;
}
inline bool planNumber(matjson::Value const& v,char const* key,double& result) {
    auto n=v[key].asDouble();if(!n||!std::isfinite(n.unwrap()))return false;result=n.unwrap();return true;
}
struct RhythmScore {
    bool enabled=false;std::string error,report;
    matjson::Value inputs=matjson::Value::array();
};
// Compose the designer's actions, not a minimum-input route or a physics model.
// Motifs use musical beats; native placement/replay remains authoritative.
inline RhythmScore compileRhythm(matjson::Value const& plan) {
    RhythmScore out;auto const& clock=plan["rhythm"];
    if(clock.isNull()) {
        for(auto const& p:plan["phrases"])if(p.contains("score")&&!p["score"].isNull())out.error="Phrase score needs a shared rhythm clock and motifs.";
        return out;
    }
    out.enabled=true;
    auto fail=[&](std::string error){out.error=std::move(error);out.inputs=matjson::Value::array();out.report.clear();return out;};
    double bpm=0,offset=0;
    if(!clock.isObject()||!planNumber(clock,"bpm",bpm)||bpm<30||bpm>300||
       (clock.contains("offset")&&!planNumber(clock,"offset",offset))||offset< -180||offset>180)
        return fail("rhythm needs bpm30..300 and optional finite offset seconds within +/-180. A grid is not proof of song synchronization.");
    struct Motif {double beats;std::vector<std::pair<double,double>> notes;};
    std::map<std::string,Motif> motifs;
    auto const& definitions=clock["motifs"];
    if(!definitions.isArray()||definitions.size()==0||definitions.size()>32)return fail("Provide1..32 named rhythm motifs.");
    for(auto const& m:definitions){
        auto id=m["id"].asString();double beats=0;
        if(!id||id.unwrap().empty()||id.unwrap().size()>64||motifs.contains(id.unwrap())||!planNumber(m,"beats",beats)||beats<.25||beats>64)
            return fail("Motifs need unique nonempty id<=64 and beats0.25..64.");
        auto const& notes=m["notes"];if(!notes.isArray()||notes.size()==0||notes.size()>64)return fail("Each motif needs1..64 notes {at,hold} in beats.");
        Motif motif{beats,{}};double previousEnd=-1;
        for(auto const& note:notes){double at=0,hold=0;
            if(!planNumber(note,"at",at)||!planNumber(note,"hold",hold)||at<0||hold<=0||at+hold>beats+.000001||at<=previousEnd)
                return fail("Motif notes must be ordered, disjoint positive holds inside its beat span, with a release gap between actions.");
            motif.notes.emplace_back(at,hold);previousEnd=at+hold;
        }
        motifs.emplace(id.unwrap(),std::move(motif));
    }
    std::vector<replay::TimedInput> events;size_t scored=0;
    std::ostringstream report;report.imbue(std::locale::classic());report<<std::fixed<<std::setprecision(3);
    report<<"RHYTHM SCORE: "<<bpm<<" BPM, grid offset="<<offset<<"s. This is an authored/provisional grid, not measured song sync or playable geometry.\n";
    for(auto const& phrase:plan["phrases"]){
        auto const& score=phrase["score"];if(score.isNull())continue;
        auto id=score["motif"].asString();double first=0,repeats=1,stretch=1,holdScale=1,a=0,b=0;
        if(!score.isObject()||!id||!motifs.contains(id.unwrap())||!planNumber(score,"first_beat",first)||first<0||first>4096||
           (score.contains("repeats")&&!planNumber(score,"repeats",repeats))||repeats<1||repeats>32||repeats!=std::floor(repeats)||
           (score.contains("stretch")&&!planNumber(score,"stretch",stretch))||stretch<.25||stretch>4||
           (score.contains("hold_scale")&&!planNumber(score,"hold_scale",holdScale))||holdScale<.25||holdScale>4||
           !planNumber(phrase,"start",a)||!planNumber(phrase,"end",b)||a<0||b<=a||b>180)
            return fail("Phrase score needs a known motif, first_beat>=0, repeats integer1..32, stretch/hold_scale0.25..4 and a valid phrase interval.");
        auto const& motif=motifs.at(id.unwrap());double unit=60/bpm;
        double blockStart=offset+first*unit,blockEnd=blockStart+motif.beats*repeats*stretch*unit;
        if(blockStart<a-.000001||blockEnd>b+.000001)return fail("The complete motif cycles must fit their phrase; choose first_beat/repeats/stretch to leave deliberate entry/exit recovery.");
        size_t before=events.size();
        for(int cycle=0;cycle<int(repeats);++cycle)for(auto [at,hold]:motif.notes){
            double press=blockStart+(cycle*motif.beats+at)*stretch*unit;
            double release=press+hold*holdScale*stretch*unit;
            if(at+hold*holdScale>motif.beats+.000001||release>b+.000001)return fail("Scaled hold crosses its motif/phrase boundary. Author a release gap or explicit native controls for a held handoff.");
            if(events.size()>=2048)return fail("Rhythm score exceeds2048 changes; simplify motif subdivision rather than flooding the input stream.");
            events.push_back({double(float(press)),1,1,true});events.push_back({double(float(release)),1,1,false});
        }
        ++scored;report<<phrase["name"].asString().unwrapOr("phrase")<<": "<<id.unwrap()<<" x"<<repeats<<", "<<(events.size()-before)/2<<" gestures, cycles "<<blockStart<<".."<<blockEnd<<"s; remaining phrase space is intentional recovery.\n";
    }
    if(!scored)return fail("A rhythm clock needs at least one phrase score reference; unscored phrases remain explicit/manual mechanics.");
    std::stable_sort(events.begin(),events.end(),[](auto const& a,auto const& b){return a.time<b.time;});
    if(!replay::validPlan(events))return fail("Composed holds overlap or collapse on the native float clock. Keep release gaps; no hidden releases or automatic sorting repair is performed.");
    double previous=-1;
    for(auto const& e:events){if(e.time<=previous)return fail("Two rhythm changes share a command time. Separate them instead of relying on undefined ordering.");previous=e.time;
        auto v=matjson::Value::object();v["time"]=e.time;v["down"]=e.down;v["player"]=1;v["button"]=1;out.inputs.push(v);
    }
    out.report=report.str()+"Use run_native_replay(inputs=planned) on an open route rig, then fit measured geometry and re-test the same score. Cube hold length does not change jump height. No music, physics, fun or difficulty guarantee.\n";
    return out;
}
// Validate before replacing durable intent. Plans never modify geometry or
// pretend that a declared mode/cue has been observed in the game.
inline std::string validatePlan(matjson::Value const& plan) {
    if(!plan.isObject()||plan.dump().size()>40000)return "Plan must be an object of at most40KB.";
    auto style=plan["style"].asString().unwrapOr("");
    if(style!="mixed"&&style!="flow"&&style!="memory")return "style must be mixed, flow or memory.";
    if(!planText(plan,"difficulty")||!planText(plan,"musical_motif"))return "Describe difficulty intent and musical_motif; a star label alone is not a control design.";
    auto const& phrases=plan["phrases"];
    if(!phrases.isArray()||phrases.size()==0||phrases.size()>48)return "Provide1..48 contiguous phrases starting at0s.";
    double cursor=0;std::set<std::string> phraseNames;
    for(auto const& p:phrases) {
        double start=0,end=0;
        if(!planNumber(p,"start",start)||!planNumber(p,"end",end)||std::abs(start-cursor)>.001||end<=start||end>180)
            return "Phrase intervals must be finite, positive, contiguous from0s, and end by180s.";
        for(auto key:{"name","motif","challenge","recovery","entry","exit"})if(!planText(p,key))return std::string("Every phrase needs ")+key+" (nonempty, at most600 characters).";
        auto name=p["name"].asString().unwrapOr("");
        if(phraseNames.contains(name))return "Phrase names must be unique so development and diagnostics refer to the correct source.";
        auto const& development=p["development"];
        if(!development.isNull()) {
            auto role=development["role"].asString().unwrapOr("");
            if(role!="teach"&&role!="develop"&&role!="contrast"&&role!="climax"&&role!="recover")return "development.role must be teach, develop, contrast, climax or recover.";
            if(!planText(development,"change"))return "Describe development.change: the actual gameplay difference, not a portal/count quota.";
            auto from=development["from"].asString();
            if((from&&!phraseNames.contains(from.unwrap()))||(!from&&(role=="develop"||role=="contrast"||role=="climax")))return "Development must reference an earlier phrase by from; introduce the idea before varying/combining it.";
        }
        phraseNames.insert(name);
        if(p.contains("timing_ms")&&!p["timing_ms"].isNull()) {double ms=0;if(!planNumber(p,"timing_ms",ms)||ms<5||ms>150)return "timing_ms is an explicit native forgiveness promise5..150ms, not a star rating.";}
        if(modeIndex(p["mode"].asString().unwrapOr(""))<0)return "Use native mode names cube/ship/ball/ufo/wave/robot/spider/swing; split at intended mode transitions.";
        if(p.contains("control_tests")&&!p["control_tests"].isNull()) {
            auto tests=p["control_tests"].asString();
            if(!tests||(tests.unwrap()!="observe"&&tests.unwrap()!="required"))return "control_tests must be observe or required. Required means both constant-control bypasses must be blocked, not a fun/star score.";
            if(tests.unwrap()=="required"&&end-start<1.5)return "Required varied-control phrases need at least1.5s for meaningful native windows.";
        }
        double presses=0,gap=0;
        if(!planNumber(p,"min_presses",presses)||presses<0||presses>500||presses!=std::floor(presses))return "Every phrase needs min_presses integer0..500 (actual fresh commands, not automatic jumps).";
        if(!planNumber(p,"max_idle",gap)||gap<0||gap>end-start)return "Every phrase needs max_idle in0..phrase duration;0 disables this optional cadence bound.";
        cursor=end;
    }
    auto const& rules=plan["memory_rules"];
    if(!rules.isNull()&&(!rules.isArray()||rules.size()>16))return "memory_rules must be an array of at most16 cue/recall contracts.";
    if(style=="memory"&&(!rules.isArray()||rules.size()==0))return "Memory needs a teachable rule and later recall, not random invisible hazards. Provide memory_rules.";
    std::set<std::string> names;
    if(rules.isArray())for(auto const& rule:rules) {
        for(auto key:{"id","rule","visual_cue","wrong_test"})if(!planText(rule,key,key==std::string("id")||key==std::string("wrong_test")?64:600))return "Each memory rule needs id, rule, visual_cue and a named wrong_test.";
        auto name=rule["wrong_test"].asString().unwrapOr("");
        if(!names.insert(name).second)return "Each memory rule needs its own distinct wrong_test name.";
        double a=0,b=0,c=0,d=0;
        if(!planNumber(rule,"teach_start",a)||!planNumber(rule,"teach_end",b)||!planNumber(rule,"recall_start",c)||!planNumber(rule,"recall_end",d)||a<0||b<=a||c<b||d<=c||d>cursor)
            return "Memory windows require0<=teach_start<teach_end<=recall_start<recall_end<=planned duration.";
    }
    return compileRhythm(plan).error;
}

struct PhraseObservation {
    double covered=0,matching=0,longestIdle=0;int presses=0,transitions=0;
};
template<class Samples>
std::string nativeModeReport(Samples const& samples) {
    struct Motion {double time=0,grounded=0,flat=0,low=1e20,high=-1e20;};
    std::array<Motion,8> motion{};double previous=-1,previousY=0,flatRun=0;int mode=-1;bool grounded=false;int changes=0;
    auto finishFlat=[&]{if(mode>=0&&flatRun>=.12)motion[mode].flat+=flatRun;flatRun=0;};
    for(auto const& s:samples) {
        if(s.player!=1)continue;
        if(!std::isfinite(s.t)||!std::isfinite(s.y)||s.mode<0||s.mode>7){finishFlat();previous=-1;continue;}
        if(previous>=0&&s.t>=previous&&s.t-previous<=.25) {
            motion[mode].time+=s.t-previous;if(grounded)motion[mode].grounded+=s.t-previous;
            if(mode!=s.mode){finishFlat();++changes;}
            else if(std::abs(s.y-previousY)<=.01)flatRun+=s.t-previous;
            else finishFlat();
        } else finishFlat();
        auto& m=motion[s.mode];m.low=std::min(m.low,double(s.y));m.high=std::max(m.high,double(s.y));
        previous=s.t;previousY=s.y;mode=s.mode;grounded=s.grounded;
    }
    finishFlat();
    std::ostringstream out;out.imbue(std::locale::classic());out<<std::fixed<<std::setprecision(2);
    out<<"NATIVE P1 MODE MOTION (observed interval only): "<<changes<<" mode transitions.\n";
    for(size_t i=0;i<motion.size();++i)if(motion[i].time>0) {
        auto const& m=motion[i];out<<modeNames[i]<<": "<<m.time<<"s, center Y="<<m.low<<".."<<m.high<<", constant-height runs>=120ms total "<<m.flat<<"s";
        if(i==0)out<<", native grounded flag "<<100*m.grounded/m.time<<"%";
        out<<".\n";
        if((i==1||i==3||i==4||i==7)&&m.flat/m.time>.5)
            out<<"Most observed time has constant height. Inspect native frames for passive floor/ceiling coasting versus deliberate control/recovery; this is not contact proof.\n";
    }
    out<<"Native m_isOnGround can remain true during ship flight; it is not used to infer surface contact in airborne modes.\n";
    return out.str();
}
// Samples may interleave players. Only monotonic P1 observations count;
// never count placed portals as observed mode transitions. Boundaries have a
// 100ms transition allowance. Gaps over250ms are missing evidence, not dwell.
template<class Samples,class Inputs>
PhraseObservation observePhrase(Samples const& samples,Inputs const& inputs,double start,double end,int mode) {
    PhraseObservation out;double lastT=-1;int lastMode=-1;
    for(auto const& s:samples) {
        if(s.player!=1)continue;
        double t=s.t;
        if(!std::isfinite(t)||t<0||s.mode<0||s.mode>7)continue;
        if(lastT>=0&&t>=lastT&&t-lastT<=.25) {
            double lo=std::max(start,lastT),hi=std::min(end,t);
            if(hi>lo) {out.covered+=hi-lo;if(lastMode==mode)out.matching+=hi-lo;}
            if(t>=start&&t<end&&s.mode!=lastMode)++out.transitions;
        }
        if(t<lastT) {lastT=-1;lastMode=-1;continue;}
        lastT=t;lastMode=s.mode;
    }
    double last=start;
    for(auto const& e:inputs)if(e.player==1&&e.button==1&&e.down&&std::isfinite(e.time)&&e.time>=start&&e.time<end) {
        ++out.presses;out.longestIdle=std::max(out.longestIdle,e.time-last);last=e.time;
    }
    out.longestIdle=std::max(out.longestIdle,end-last);return out;
}

// Every call includes a compact coverage report. Blocking issues represent
// intent/evidence discrepancies, never a fun, difficulty or feature score.
struct ControlCheck {std::string phrase,state;double begin=0,end=0;};
struct TimingCheck {std::string name,phrase;double event=0,offset=0,duration=0;};
struct PlanReview { std::string report,issues;std::vector<ControlCheck> missingControls;std::vector<TimingCheck> missingTimings;double requiredUntil=0; };
// Enough room for all declared phrases' local timing/control checks without
// evicting the first successful probe before collecting the last one.
inline constexpr size_t MAX_GAMEPLAY_TRIALS=512;
inline matjson::Value trialSummaries(matjson::Value const& trials,std::string const& identity) {
    auto out=matjson::Value::array();size_t begin=trials.size()>12?trials.size()-12:0;
    for(size_t i=begin;i<trials.size();++i) {
        auto const& trial=trials[i];auto row=matjson::Value::object();
        for(auto key:{"name","revision","time","requested","died","invalid","completed_interval","control_state","control_window","shift_window","shift_seconds","shift_player","shift_button"})
            if(trial.contains(key))row[key]=trial[key];
        row["matches_intended_score"]=trial["intended_score"].asString().unwrapOr("")==identity;
        out.push(std::move(row));
    }
    return out;
}
// Shift individual commands, not an entire phrase. This tests takeoff timing
// and hold length while preserving the approach and all future controls.
template<class Session>
PlanReview reviewPhraseTiming(Session const& session,std::string const& identity) {
    PlanReview out;auto parsed=matjson::parse(session.lastReplayPlan);
    auto const& phrases=session.gameplayPlan["phrases"];
    double duration=phrases.isArray()&&phrases.size()?phrases[phrases.size()-1]["end"].asDouble().unwrapOr(0):0;
    for(size_t p=0;p<phrases.size();++p) {
        auto const& phrase=phrases[p];double ms=phrase["timing_ms"].asDouble().unwrapOr(0);if(ms<=0)continue;
        auto name=phrase["name"].asString().unwrapOr("");
        double a=phrase["start"].asDouble().unwrapOr(0),b=phrase["end"].asDouble().unwrapOr(0);
        std::optional<double> firstPress,lastRelease;
        if(parsed&&parsed.unwrap().isArray())for(auto const& e:parsed.unwrap()) {
            double t=double(float(e["time"].asDouble().unwrapOr(-1)));
            if(t<a||t>=b||e["player"].asInt().unwrapOr(1)!=1||e["button"].asInt().unwrapOr(1)!=1)continue;
            if(e["down"].asBool().unwrapOr(false)){if(!firstPress)firstPress=t;}else lastRelease=t;
        }
        if(!firstPress||!lastRelease) {out.issues+=name+": timing_ms needs an actual retained press and release inside this phrase.\n";continue;}
        for(int kind=0;kind<2;++kind)for(int direction:{-1,1}) {
            double t=kind?*lastRelease:*firstPress,offset=direction*ms/1000;
            std::string key="timing-p"+std::to_string(p)+(kind?"-release":"-press")+(direction<0?"-early":"-late");
            // Execute the shifted command and observe recovery even when a
            // late final release falls just past the declared plan ending.
            double horizon=std::max(duration,t+offset+.025);
            if(t+offset<0||horizon>180) {out.issues+=name+": "+key+" needs recovery space inside the native0..180s interval. Move the boundary command or revise its timing target.\n";continue;}
            bool found=false;
            for(auto const& trial:session.gameplayTrials) {
                if(trial["revision"].asInt().unwrapOr(-1)!=session.draftRevision||trial["intended_score"].asString().unwrapOr("")!=identity||
                   trial["invalid"].asBool().unwrapOr(true)||trial["died"].asBool().unwrapOr(true)||!trial["completed_interval"].asBool().unwrapOr(false)||
                   trial["shift_player"].asInt().unwrapOr(0)!=1||trial["shift_button"].asInt().unwrapOr(0)!=1)continue;
                auto const& window=trial["shift_window"];
                double shift=0,requested=0,time=0;
                if(!window.isArray()||window.size()!=2||!window[0].isNumber()||!window[1].isNumber()||
                   !std::isfinite(window[0].asDouble().unwrapOr(-1000))||!std::isfinite(window[1].asDouble().unwrapOr(-1000))||
                   std::abs(window[0].asDouble().unwrapOr(-1000)-t)>1e-7||std::abs(window[1].asDouble().unwrapOr(-1000)-t)>1e-7||
                   !planNumber(trial,"shift_seconds",shift)||std::abs(shift-offset)>1e-7||
                   !planNumber(trial,"requested",requested)||requested<horizon-.001||!planNumber(trial,"time",time)||time<horizon-.025)continue;
                auto const& differences=trial["difference_times"];bool changed=false,onlyThisEvent=differences.isArray();
                for(auto const& d:differences){double v=d.asDouble().unwrapOr(-1000);if(!std::isfinite(v)||(std::abs(v-t)>.00002&&std::abs(v-double(float(t+offset)))>.00002))onlyThisEvent=false;else changed=true;}
                if(!changed||!onlyThisEvent)continue;
                found=true;break;
            }
            if(found)out.report+=name+": "+(kind?"release":"press")+(direction<0?" early":" late")+" survived the full requested native interval at the declared offset. Sampled check only.\n";
            else {out.missingTimings.push_back({key,name,t,offset,horizon});out.issues+=name+": missing successful current "+key+" native test at "+std::to_string(offset)+"s through the full plan. Use validate_gameplay; an observed death needs a local geometry/control repair, not more density.\n";}
        }
    }
    return out;
}
// Automatic consultation context must not present old diagnostics as current
// observations after a geometry or input-score repair.
template<class Session>
matjson::Value currentTrials(Session const& session,std::string const& identity) {
    auto rows=matjson::Value::array();
    for(auto const& trial:session.gameplayTrials)
        if(trial["revision"].asInt().unwrapOr(-1)==session.draftRevision&&
           trial["intended_score"].asString().unwrapOr("")==identity&&!trial["invalid"].asBool().unwrapOr(true))rows.push(trial);
    return rows;
}
// Active flow phrases need counterfactual observations, not just a large
// press count on a surviving route. Outcomes remain design evidence: a valid
// alternate line can be intentional and death alone does not establish fun.
template<class Session>
PlanReview reviewPhraseControls(Session const& session,std::string const& identity) {
    PlanReview out;auto const& plan=session.gameplayPlan;
    struct Contract {std::string name;int mode;double a,b;bool required;};
    std::vector<Contract> contracts;
    // Required source contracts survive plan rewrites and do not depend on a
    // subjective style label. Old hosts/tests without metadata have none.
    if constexpr(requires {session.draftMetadata;}) {
        for(auto const& source:session.draftMetadata["corridor_sources"])if(source["side"].asString().unwrapOr("")=="gated") {
            double a=0,b=0;auto mode=source["mode"].asDouble();
            if(!planNumber(source,"start",a)||!planNumber(source,"end",b)||a<0||b-a<1.5||b>180||!mode||!std::isfinite(mode.unwrap())||mode.unwrap()!=std::floor(mode.unwrap())||
                (mode.unwrap()!=1&&mode.unwrap()!=3&&mode.unwrap()!=4&&mode.unwrap()!=7)) {
                out.issues+="Invalid saved gated-corridor control contract; inspect/repair its source.\n";continue;
            }
            contracts.push_back({"corridor "+source.getKey().value_or("unnamed"),int(mode.unwrap()),a,b,true});
            out.requiredUntil=std::max(out.requiredUntil,b);
        }
    }
    auto score=matjson::parse(session.lastReplayPlan);
    if(!score||!score.unwrap().isArray()) {if(!contracts.empty())out.issues+="Required flight controls have no valid intended input score.\n";return out;}
    auto presses=[&](double a,double b){int count=0;for(auto const& event:score.unwrap()) {
        auto time=event["time"].asDouble();
        if(time&&std::isfinite(time.unwrap())&&time.unwrap()>=a&&time.unwrap()<b&&event["player"].asInt().unwrapOr(1)==1&&event["button"].asInt().unwrapOr(1)==1&&event["down"].asBool().unwrapOr(false))++count;
    }return count;};
    for(auto const& phrase:plan["phrases"]) {
        bool required=phrase["control_tests"].asString().unwrapOr("")=="required";
        if(!required&&plan["style"].asString().unwrapOr("")!="flow")continue;
        int mode=modeIndex(phrase["mode"].asString().unwrapOr(""));
        double a=phrase["start"].asDouble().unwrapOr(0),b=phrase["end"].asDouble().unwrapOr(0);
        if(mode<0||!std::isfinite(a)||!std::isfinite(b)||a<0||b-a<1.5||b>180)continue;
        if(presses(a,b)<2){if(required)out.issues+="Required varied-control phrase needs at least two retained fresh presses.\n";continue;}
        bool covered=false;
        for(auto const& c:contracts)if(c.mode==mode&&c.a>=a&&c.b<=b&&c.b-c.a>=(b-a)*.8)covered=true;
        if(!covered)contracts.push_back({phrase["name"].asString().unwrapOr(""),mode,a,b,required});
    }
    for(auto const& contract:contracts) {
        auto const& name=contract.name;int mode=contract.mode;double a=contract.a,b=contract.b;
        if(contract.required&&presses(a,b)<2){out.issues+=name+": required varied flight has fewer than two retained fresh presses; rebuild purposeful controls and replay.\n";continue;}
        bool found[2]{},bypass[2]{};
        for(auto const& trial:session.gameplayTrials) {
            if(trial["revision"].asInt().unwrapOr(-1)!=session.draftRevision||trial["intended_score"].asString().unwrapOr("")!=identity||trial["invalid"].asBool().unwrapOr(true))continue;
            auto state=trial["control_state"].asString().unwrapOr("");int kind=state=="released"?0:state=="held"?1:-1;
            auto const& window=trial["control_window"];double begin=0,end=0;
            if(kind<0||!window.isArray()||window.size()!=2)continue;
            auto first=window[0].asDouble(),last=window[1].asDouble();if(!first||!last)continue;
            begin=first.unwrap();end=last.unwrap();
            if(!std::isfinite(begin)||!std::isfinite(end)||begin<a-.001||end>b+.001||end-begin<(b-a)*.5)continue;
            double time=trial["time"].asDouble().unwrapOr(-1),coverage=trial["control_coverage"].asDouble().unwrapOr(-1);
            if(!std::isfinite(time)||time<begin+.05||!std::isfinite(coverage)||coverage<.025||coverage<std::min(time,end)-begin-.05||
               trial["requested"].asDouble().unwrapOr(-1)<end||trial["control_start_mode"].asInt().unwrapOr(-1)!=mode)continue;
            bool died=trial["died"].asBool().unwrapOr(false);
            if(!died&&time<end-.025)continue;
            auto const& dwell=trial["control_mode_dwell"];
            if(!dwell.isArray()||dwell.size()!=8||dwell[mode].asDouble().unwrapOr(-1)<coverage-.05)continue;
            bool changed=false,onlyWindow=true;
            if(trial["difference_times"].isArray())for(auto const& value:trial["difference_times"]) {
                double t=value.asDouble().unwrapOr(-1);
                if(!std::isfinite(t)||t<begin-.00001||t>end+.00001)onlyWindow=false;
                if(t<=std::min(time,end))changed=true;
            }
            if(!changed||!onlyWindow)continue;
            found[kind]=true;
            out.report+=name+" constant-"+state+": "+(died&&time<end-.025?"blocked inside tested window.":"crossed tested window; inspect for a bypass or intentional alternate line before approving the motif.")+"\n";
            if(contract.required&&(!died||time>=end-.025)&&!bypass[kind]) {
                bypass[kind]=true;
                out.issues+=name+": constant-"+state+" crossed a required varied-control window on this revision. This is an unresolved bypass of the authored control intent. Repair the geometry/motif, re-test both controls, and restore the intended replay; counts or a self-review cannot approve it.\n";
            }
        }
        for(int kind=0;kind<2;++kind)if(!found[kind]) {
            auto state=std::string(kind?"held":"released");double begin=a+.1,end=b-.05;
            // Retest a previous scenario after a repair, without carrying its
            // outcome forward. This preserves a discovered delayed-hold bypass.
            for(auto const& old:session.gameplayTrials) {
                auto const& window=old["control_window"];
                if(old["intended_score"].asString().unwrapOr("")!=identity||old["control_state"].asString().unwrapOr("")!=state||
                   old["invalid"].asBool().unwrapOr(true)||old["control_start_mode"].asInt().unwrapOr(-1)!=mode||!window.isArray()||window.size()!=2)continue;
                auto x=window[0].asDouble(),y=window[1].asDouble();
                if(x&&y&&std::isfinite(x.unwrap())&&std::isfinite(y.unwrap())&&x.unwrap()>=a&&y.unwrap()<=b&&y.unwrap()-x.unwrap()>=(b-a)*.5){begin=x.unwrap();end=y.unwrap();}
            }
            out.missingControls.push_back({name,state,begin,end});
            out.issues+=name+": missing current constant-"+state+" native control test over at least half this active phrase. Use validate_gameplay to collect missing tests and restore intended playback, or inputs=last, diagnostic=name, control_window=[start,end] inside the phrase, control_state="+state+". Early approach failures, stale/changed scores and missing mode coverage do not count.\n";
        }
    }
    return out;
}
template<class Session>
PlanReview reviewPlan(Session const& session) {
    PlanReview out;auto const& plan=session.gameplayPlan;
    if(!plan.isObject()||plan.size()==0) {
        out.report="GAMEPLAY PLAN: none. Use plan_gameplay before detailed art; plan mode-specific phrases, control/difficulty and recovery rather than a repeating cube floor.\n";
        auto score=matjson::parse(session.lastReplayPlan);auto controls=reviewPhraseControls(session,score?inputIdentity(score.unwrap()):std::string());
        out.issues=controls.issues;out.report+=controls.report;return out;
    }
    auto invalid=validatePlan(plan);if(!invalid.empty()){out.issues="Invalid gameplay plan: "+invalid+"\n";out.report=out.issues;return out;}
    auto intended=matjson::parse(session.lastReplayPlan);
    auto identity=intended?inputIdentity(intended.unwrap()):std::string();
    bool current=session.traceRevision==session.draftRevision&&!session.traceActive&&!session.traceDiagnostic;
    std::string cadence;
    std::ostringstream report;report.imbue(std::locale::classic());report<<std::fixed<<std::setprecision(2);
    report<<"GAMEPLAY PHRASE PLAN (intent, not a quality certificate): "<<plan["style"].asString().unwrapOr("")<<"; "<<plan["difficulty"].asString().unwrapOr("")<<". Musical motif: "<<plan["musical_motif"].asString().unwrapOr("")<<". Full source: plan_gameplay.\n";
    report<<compileRhythm(plan).report;
    bool developed=false,recovered=false;
    for(auto const& p:plan["phrases"]) {
        auto role=p["development"]["role"].asString().unwrapOr("");
        developed|=role=="develop"||role=="contrast"||role=="climax";recovered|=role=="recover";
        if(!role.empty())report<<p["name"].asString().unwrapOr("")<<" design role="<<role<<"; "<<p["development"]["change"].asString().unwrapOr("")<<". Check this difference in actual play.\n";
    }
    if(plan["phrases"].size()>2&&!developed)report<<"DESIGN QUESTION: how is the opening idea developed, contrasted or combined? Repeating it with portals is not development. Optional development links can make this explicit.\n";
    if(plan["phrases"].size()>2&&!recovered)report<<"DESIGN QUESTION: where does tension release into a readable recovery? Recovery can occur within a phrase; an extra empty section is not compulsory.\n";
    if(!current||!session.traceReplayCommands||session.playPhysicsTrace.empty()) {
        out.issues="Gameplay plan has no current intended native command trace. Replay inputs=last; diagnostic/wrong-choice trials cannot qualify the correct score.\n";
    } else {
        for(auto const& p:plan["phrases"]) {
            double a=p["start"].asDouble().unwrapOr(0),b=p["end"].asDouble().unwrapOr(0);
            int mode=modeIndex(p["mode"].asString().unwrapOr(""));
            auto observed=observePhrase(session.playPhysicsTrace,session.playInputs,a,b,mode);
            auto name=p["name"].asString().unwrapOr("");
            report<<name<<" ["<<a<<","<<b<<") "<<modeNames[mode]<<": native coverage "<<observed.covered<<"s, intended-mode dwell "<<observed.matching<<"s, "<<observed.presses<<" fresh jump presses, longest no-press interval "<<observed.longestIdle<<"s, "<<observed.transitions<<" observed mode changes.\n";
            if(observed.covered<b-a-.1)out.issues+=name+": native coverage is incomplete.\n";
            if(observed.matching<std::max(0.,b-a-.2))out.issues+=name+": intended mode was not observed for this phrase (100ms boundary allowance). Repair/retest actual portal placement and entry state.\n";
            if(observed.presses<p["min_presses"].asInt().unwrapOr(0))cadence+=name+": fewer fresh commands than the authored motif requires; held auto-jumps are not extra presses.\n";
            double maximum=p["max_idle"].asDouble().unwrapOr(0);
            if(maximum>0&&observed.longestIdle>maximum+.025)cadence+=name+": longer idle interval than planned. Inspect musical pacing; random hazard spam is not a repair.\n";
        }
    }
    auto controls=reviewPhraseControls(session,identity);report<<controls.report;out.issues+=controls.issues;
    auto timing=reviewPhraseTiming(session,identity);report<<timing.report;out.issues+=timing.issues;
    if(plan["memory_rules"].isArray())for(auto const& rule:plan["memory_rules"]) {
        auto label=rule["wrong_test"].asString().unwrapOr("");bool found=false;
        double a=rule["recall_start"].asDouble().unwrapOr(0),b=rule["recall_end"].asDouble().unwrapOr(0);
        for(auto const& trial:session.gameplayTrials) {
            if(trial["intended_score"].asString().unwrapOr("")!=identity)continue;
            if(trial["name"].asString().unwrapOr("")!=label||trial["revision"].asInt().unwrapOr(-1)!=session.draftRevision||
               !trial["died"].asBool().unwrapOr(false)||trial["invalid"].asBool().unwrapOr(true))continue;
            double t=trial["time"].asDouble().unwrapOr(-1);bool changed=false,effectiveBeforeFailure=false,onlyWindow=true;
            if(trial["difference_times"].isArray())for(auto const& value:trial["difference_times"]) {
                double v=value.asDouble().unwrapOr(-1);changed=true;if(v<=t)effectiveBeforeFailure=true;if(v<a||v>b)onlyWindow=false;
            }
            if(changed&&effectiveBeforeFailure&&onlyWindow&&t>=a&&t<=b+.1)found=true;
        }
        if(!found)out.issues+="Memory rule "+rule["id"].asString().unwrapOr("")+": missing current native wrong-choice test '"+label+"'. Run explicit diagnostic inputs differing ONLY in its recall window; a death before recall or an unchanged score is not evidence.\n";
    }
    report<<"Review entry/exit momentum, hazard readability and early/late recovery in native frames. Counts/portal variety do not establish difficulty or fun. Memory cue visibility/learnability and flow musicality still require visual/play review.\n";
    out.issues+=cadence;out.report=report.str()+out.issues;return out;
}

// A diagnostic must retain the exact intended score. Symmetric difference
// identifies which absolute command times changed; it cannot label the same
// schedule a successful memory counterexample.
inline matjson::Value inputDifferences(matjson::Value const& intended,matjson::Value const& diagnostic) {
    auto result=matjson::Value::array();std::set<std::string> before,after;
    auto keys=[](matjson::Value const& list,auto& set) {if(list.isArray())for(auto const& e:list) {
        auto key=matjson::Value::array();key.push(double(float(e["time"].asDouble().unwrapOr(-1))));key.push(e["player"].asInt().unwrapOr(1));key.push(e["button"].asInt().unwrapOr(1));key.push(e["down"]);set.insert(key.dump());
    }};
    keys(intended,before);keys(diagnostic,after);
    std::set<double> times;
    auto changed=[&](auto const& a,auto const& b){for(auto const& key:a)if(!b.contains(key)){auto value=matjson::parse(key);if(value)times.insert(value.unwrap()[0].asDouble().unwrapOr(-1));}};
    changed(before,after);changed(after,before);for(double t:times)result.push(t);return result;
}
}

// Gameplay edit.
namespace editorai::gameplay {
// Modifier also includes visual triggers899/1006/1007. Restrict that category
// to the five speed portals in the bundled2.2081 catalog; never classify every
// EffectGameObject/Modifier as a gameplay mechanic.
template<class Type>
bool protectedNativeInteraction(Type native,int id) {
    switch(native) {
        case Type::InverseGravityPortal:case Type::NormalGravityPortal:
        case Type::ShipPortal:case Type::CubePortal:case Type::BallPortal:
        case Type::UfoPortal:case Type::WavePortal:case Type::RobotPortal:
        case Type::SpiderPortal:case Type::SwingPortal:case Type::TeleportPortal:
        case Type::RegularSizePortal:case Type::MiniSizePortal:case Type::DualPortal:
        case Type::SoloPortal:case Type::GravityTogglePortal:
        case Type::YellowJumpPad:case Type::PinkJumpPad:case Type::GravityPad:
        case Type::RedJumpPad:case Type::SpiderPad:case Type::YellowJumpRing:
        case Type::PinkJumpRing:case Type::GravityRing:case Type::GreenRing:
        case Type::DropRing:case Type::RedJumpRing:case Type::CustomRing:
        case Type::DashRing:case Type::GravityDashRing:case Type::SpiderOrb:
        case Type::TeleportOrb:return true;
        case Type::Modifier:return id==200||id==201||id==202||id==203||id==1334;
        default:return false;
    }
}
// Classify with initialized native object types in the engine, not catalog
// names. Count exact interactive IDs in the replaced center interval. This
// detects a forgotten portal/orb without forcing its old position to survive.
template<class Classifier>
std::string removedInteractions(matjson::Value const& before,matjson::Value const& replacement,
    double x0,double x1,Classifier classify) {
    std::map<int,int> counts;
    for(auto const& object:before) {
        double x=object["x"].asDouble().unwrapOr(0);
        if(x>=x0&&x<=x1)if(int id=classify(object);id>0)++counts[id];
    }
    for(auto const& object:replacement)if(int id=classify(object);id>0)--counts[id];
    std::string missing;
    for(auto [id,count]:counts)if(count>0)missing+="ID"+std::to_string(id)+" x"+std::to_string(count)+"; ";
    return missing;
}
}

// Gameplay validation.
namespace editorai::validation {
struct Step {std::string name,state;double duration=0,begin=0,end=0;bool intended=true,final=false;bool timing=false;double offset=0;};
struct Plan {std::vector<Step> steps;std::string error;};
inline std::string feedback(bool failed,std::string const& issues,std::string const& controls,std::string nativeReport) {
    // The worker keeps a bounded prefix. Never hide the repair behind raw data.
    return std::string(failed||!issues.empty()?"GAMEPLAY REPAIR REQUIRED. ":"Measured gameplay checks collected. ")+
        (!issues.empty()?"\nUnresolved validation:\n"+issues+"\n":std::string())+
        "Intended playback restored; this is not a difficulty, fun, standalone-clear or feature certificate.\n"+
        controls+"\nNative replay detail:\n"+nativeReport;
}
template<class Session>
Plan makePlan(Session const& session,double duration,std::string const& identity,size_t timingBudget=6) {
    Plan out;
    if(!std::isfinite(duration)||duration<.1||duration>180){out.error="Validation duration must be0.1..180s.";return out;}
    auto error=gameplay::validatePlan(session.gameplayPlan);
    if(!error.empty()){out.error="Store a valid plan_gameplay before validation: "+error;return out;}
    auto const& phrases=session.gameplayPlan["phrases"];
    if(phrases.size()&&phrases[phrases.size()-1]["end"].asDouble().unwrapOr(181)>duration+.001) {
        out.error="Validation must cover the whole declared gameplay plan; use its full duration, preserving future inputs.";return out;
    }
    auto review=gameplay::reviewPhraseControls(session,identity);
    if(review.requiredUntil>duration+.001){out.error="Validation must reach the complete saved gated-corridor interval, even if an old diagnostic covered a shorter window.";return out;}
    auto controls=std::move(review.missingControls);
    for(auto const& control:controls)if(control.end>duration+.001){out.error="Validation must reach the saved required-control corridor/window end, not only a shortened plan. Repair/undo that source or use the full duration.";return out;}
    auto timings=gameplay::reviewPhraseTiming(session,identity).missingTimings;
    out.steps.push_back({"intended baseline","",duration,0,0,true,controls.empty()&&timings.empty()});
    for(size_t i=0;i<controls.size();++i) {
        auto const& control=controls[i];
        size_t phraseIndex=0;while(phraseIndex<phrases.size()&&phrases[phraseIndex]["name"].asString().unwrapOr("")!=control.phrase)++phraseIndex;
        std::string key="p"+std::to_string(phraseIndex);
        if(phraseIndex==phrases.size()) {
            uint64_t hash=14695981039346656037ull;
            for(unsigned char c:control.phrase){hash^=c;hash*=1099511628211ull;}
            key="c"+std::to_string(hash); // stable named-source identity, not insertion order
        }
        out.steps.push_back({"validation-"+key+"-"+control.state,control.state,
            std::min(duration,control.end+.1),control.begin,control.end,false,false});
    }
    for(size_t i=0;i<std::min({timings.size(),timingBudget,size_t(12)});++i) {
        auto const& t=timings[i];out.steps.push_back({t.name,"",std::max(duration,t.duration),t.event,t.event,false,false,true,t.offset});
    }
    if(!controls.empty()||!timings.empty())out.steps.push_back({"intended final replay","",duration,0,0,true,true});
    return out;
}
}
