#pragma once
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include <cstdint>

// Native input search.
namespace editorai::replay {
struct TimedInput {double time;int player=1,button=1;bool down=false;};
struct InputVariant {double offset;std::vector<TimedInput> inputs;};
inline bool validPlan(std::vector<TimedInput> const& plan) {
    if(plan.size()>5000)return false;
    double previous=-1;bool held[2][3]{};
    for(auto const& event:plan) {
        if(!std::isfinite(event.time)||event.time<0||event.time>180||event.time<previous||
           event.player<1||event.player>2||event.button<1||event.button>3)return false;
        if(held[event.player-1][event.button-1]==event.down)return false;
        previous=event.time;held[event.player-1][event.button-1]=event.down;
    }
    return true;
}
// A single deliberate native timing probe, preserving all other commands.
// Reject reordering/boundary collisions rather than silently sorting the score.
inline bool shiftDiagnostic(std::vector<TimedInput> const& base,double begin,double end,double offset,
    std::vector<TimedInput>& out,std::string& error,int player=0,int button=0) {
    out.clear();error.clear();
    if(!validPlan(base)||!std::isfinite(begin)||!std::isfinite(end)||!std::isfinite(offset)||
       begin<0||end<begin||end>180||offset==0||std::abs(offset)>.2||player<0||player>2||button<0||button>3) {
        error="Timing diagnostic needs a valid score, window0..180s and nonzero shift within+/-0.2s.";return false;
    }
    // Match selection on the native float clock, including zero-width local
    // probes of a score originally serialized with decimal double timestamps.
    begin=double(float(begin));end=double(float(end));
    auto shifted=base;bool affected=false;
    for(auto& event:shifted)if((!player||event.player==player)&&(!button||event.button==button)&&
        double(float(event.time))>=begin&&double(float(event.time))<=end){event.time+=offset;affected=true;}
    // Other buttons may now precede this command at the same native instant.
    // Keep simultaneous different controls valid, but do not repair an inversion
    // of the same player's button state by silently sorting it.
    auto ordered=shifted;
    std::stable_sort(ordered.begin(),ordered.end(),[](auto const& a,auto const& b){return a.time<b.time;});
    bool localOrder=true;double last[2][3]{{-1,-1,-1},{-1,-1,-1}};
    if(!player&&!button&&!validPlan(shifted))localOrder=false;
    for(auto const& e:shifted){auto& previous=last[e.player-1][e.button-1];if(e.time<=previous)localOrder=false;previous=e.time;}
    if(!affected||!localOrder||!validPlan(ordered)) {
        error="Timing shift affects no command or breaks command order/held states at a boundary. Inspect the local hold/release spacing; no score changed.";return false;
    }
    out=std::move(ordered);return true;
}
// Counterfactual P1 jump control in [begin,end), with the authored state
// restored at end. Preserve the approach, future score and every other button.
// Native timestamps are floats; normalize once so decimal boundary commands
// cannot accidentally fall on the other side after a saved-score round trip.
inline bool constantDiagnostic(std::vector<TimedInput> const& base,double begin,double end,bool down,
    std::vector<TimedInput>& out,std::string& error) {
    out.clear();error.clear();
    if(!validPlan(base)||!std::isfinite(begin)||!std::isfinite(end)||begin<0||end>180||end-begin<.05) {
        error="Constant-control diagnostic needs a valid score and a window of at least0.05s within0..180s.";return false;
    }
    begin=double(float(begin));end=double(float(end));
    auto canonical=base;for(auto& e:canonical)e.time=double(float(e.time));
    if(!validPlan(canonical)||end<=begin){error="Native timestamp rounding invalidates this score/window; nothing changed.";return false;}
    std::vector<TimedInput> candidate;bool before=false,after=false;
    for(auto const& e:canonical) {
        if(e.player==1&&e.button==1&&e.time<=end)after=e.down;
        if(e.time<begin){candidate.push_back(e);if(e.player==1&&e.button==1)before=e.down;}
    }
    if(before!=down)candidate.push_back({begin,1,1,down});
    for(auto const& e:canonical)if(e.time>=begin&&e.time<=end&&(e.player!=1||e.button!=1))candidate.push_back(e);
    if(down!=after)candidate.push_back({end,1,1,after});
    for(auto const& e:canonical)if(e.time>end)candidate.push_back(e);
    if(!validPlan(candidate)){error="Constant-control diagnostic exceeds the command budget or breaks a boundary state; nothing changed.";return false;}
    std::vector<TimedInput> oldControl,newControl;
    for(auto const& e:canonical)if(e.player==1&&e.button==1)oldControl.push_back(e);
    for(auto const& e:candidate)if(e.player==1&&e.button==1)newControl.push_back(e);
    bool different=oldControl.size()!=newControl.size();
    if(!different)for(size_t i=0;i<oldControl.size();++i)
        if(oldControl[i].time!=newControl[i].time||oldControl[i].down!=newControl[i].down){different=true;break;}
    if(!different){error="The retained score already uses that constant control in this window; this is not a counterfactual test.";return false;}
    out=std::move(candidate);return true;
}
// Replace only a named absolute time window in a retained score, preserving
// all approach/future controls. Boundary holds must remain explicit and valid.
inline bool replacePlanWindow(std::vector<TimedInput> const& base,double begin,double end,
    std::vector<TimedInput> const& replacement,std::vector<TimedInput>& out,std::string& error) {
    out.clear();error.clear();
    if(!validPlan(base)||!std::isfinite(begin)||!std::isfinite(end)||begin<0||end<begin||end>180) {
        error="Invalid retained plan or time window; nothing changed.";return false;
    }
    for(auto const& event:replacement)if(!std::isfinite(event.time)||event.time<begin||event.time>end) {
        error="Replacement inputs must lie within plan_window (absolute seconds); nothing changed.";return false;
    }
    auto merged=replacement;
    for(auto const& event:base)if(event.time<begin||event.time>end)merged.push_back(event);
    std::stable_sort(merged.begin(),merged.end(),[](auto const& a,auto const& b){return a.time<b.time;});
    if(!validPlan(merged)) {
        error="The edited plan has an invalid/repeated held state across a window boundary. Include the needed press/release pair or widen the edited window. No release was invented; prior/future inputs are unchanged.";return false;
    }
    out=std::move(merged);return true;
}
// A prefix experiment edits only its observed prefix by default. A no-input
// control is diagnostic, not a new intended rhythm. Explicit replacement still
// permits intentionally discarding a suffix, without inventing boundary releases.
inline bool proposePlan(std::vector<TimedInput> const& base,std::vector<TimedInput> const& proposal,
    double observed,bool replaceAll,std::vector<TimedInput>& out,bool& diagnostic,bool& merged,std::string& error) {
    out.clear();error.clear();diagnostic=false;merged=false;
    if(!validPlan(proposal)||!std::isfinite(observed)||observed<.1||observed>180||(!replaceAll&&!validPlan(base))) {
        error="Invalid proposed/retained input plan or observation duration; nothing changed.";return false;
    }
    if(replaceAll){out=proposal;return true;}
    if(proposal.empty()&&!base.empty()){out=base;diagnostic=true;return true;}
    bool oldFuture=std::any_of(base.begin(),base.end(),[&](auto const& e){return e.time>observed;});
    bool newFuture=std::any_of(proposal.begin(),proposal.end(),[&](auto const& e){return e.time>observed;});
    if(oldFuture&&!newFuture) {
        if(!replacePlanWindow(base,0,observed,proposal,out,error))return false;
        merged=true;return true;
    }
    out=proposal;return true;
}
inline bool matchesObservedPlan(std::vector<TimedInput> const& proposal,std::vector<TimedInput> const& delivered,
    double until,double tolerance=.0125) {
    if(!validPlan(proposal)||!validPlan(delivered)||!std::isfinite(until)||until<0||until>180.1||
       !std::isfinite(tolerance)||tolerance<0||tolerance>.025)return false;
    size_t at=0;
    for(auto const& expected:proposal) {
        if(expected.time>until+1e-6)break;
        if(at>=delivered.size())return false;
        auto const& actual=delivered[at++];
        if(actual.player!=expected.player||actual.button!=expected.button||actual.down!=expected.down||
           std::abs(actual.time-expected.time)>tolerance)return false;
    }
    return at==delivered.size();
}
// Keep the full plan independently; the native experiment can observe a prefix
// without deleting future actions or fabricating a release at the cutoff.
inline std::vector<TimedInput> observationPrefix(std::vector<TimedInput> const& plan,double until) {
    std::vector<TimedInput> out;
    if(!std::isfinite(until)||until<.1||until>180)return out;
    for(auto const& input:plan)if(input.time<=until)out.push_back(input);
    return out;
}
inline std::string canonicalMechanic(std::string event) {
    for(auto& c:event)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
    for(auto const* color:{"yellow ","pink ","red ","blue ","green ","black "})
        if(event==std::string(color)+"orb activated")return "orb activated";
    if(event=="orb activation")return "orb activated";
    if(event=="pad activation")return "pad activated";
    for(auto const* known:{"","orb activated","orb touched","pad activated","normal jump","ufo jump","ball gravity switch","spider teleport","swing gravity switch","robot boost start","robot boost stop","dash start","dash stop","teleported","cube portal","ship portal","ball portal","ufo portal","wave portal","robot portal","spider portal","swing portal"})if(event==known)return event;
    return "!unknown";
}
// Preserve action order and hold lengths inside the selected window. Native
// execution decides whether a candidate actually works; this predicts no physics.
inline std::vector<InputVariant> timingVariants(const std::vector<TimedInput>& base,double duration,double begin,double end,double radius,double step,double observationDuration=0) {
    std::vector<InputVariant> out;
    if(base.empty() || base.size()>300 || !std::isfinite(duration)||duration<.1||duration>180||
       !std::isfinite(begin)||!std::isfinite(end)||begin<0||end<begin||end>duration||
       !std::isfinite(radius)||radius<0||radius>.2||!std::isfinite(step)||step<.0125||step>.1)return out;
    if(!std::isfinite(observationDuration)||(observationDuration!=0&&(observationDuration<.1||observationDuration>duration)))return out;
    const double observed=observationDuration>0?observationDuration:duration;
    int requested=int(std::floor(radius/step+1e-7));
    int count=std::min(observed<=6?8:4,requested);
    double spacing=count && requested>count?radius/count:step;
    for(int attempt=0;attempt<=count*2;++attempt){
        double offset=attempt==0?0:((attempt%2)?-1.:1.)*((attempt+1)/2)*spacing;
        InputVariant variant{offset,base};bool held[2][3]{};bool valid=true;double previous=-1;bool affected=false;
        for(auto& input:variant.inputs){
            if(input.time>=begin && input.time<=end){input.time+=offset;affected=true;}
            if(!std::isfinite(input.time)||input.time<0||input.time>duration||input.time<previous||input.player<1||input.player>2||input.button<1||input.button>3){valid=false;break;}
            if(held[input.player-1][input.button-1]==input.down){valid=false;break;}
            held[input.player-1][input.button-1]=input.down;previous=input.time;
        }
        if(valid && affected)out.push_back(std::move(variant));
    }
    return out;
}
// Search an additional activation tap while preserving the authored approach.
// Every candidate runs through native physics; inserting a tap predicts no hit.
inline std::vector<InputVariant> tapVariants(const std::vector<TimedInput>& base,double duration,double begin,double end,double step,double tapDuration,double observationDuration=0) {
    std::vector<InputVariant> out;
    if(base.size()>298 || !std::isfinite(duration)||duration<.1||duration>180 ||
       !std::isfinite(begin)||!std::isfinite(end)||begin<0||end<begin||end>duration||end-begin>2 ||
       !std::isfinite(step)||step<.0125||step>.1 || !std::isfinite(tapDuration)||tapDuration<.02||tapDuration>.2)return out;
    bool originalHeld[2][3]{};double previous=-1;
    for(auto const& input:base) {
        if(!std::isfinite(input.time)||input.time<0||input.time>duration||input.time<previous||input.player<1||input.player>2||input.button<1||input.button>3)return out;
        if(originalHeld[input.player-1][input.button-1]==input.down)return out;
        originalHeld[input.player-1][input.button-1]=input.down;previous=input.time;
    }
    if(!std::isfinite(observationDuration)||(observationDuration!=0&&(observationDuration<.1||observationDuration>duration)))return out;
    const double observed=observationDuration>0?observationDuration:duration;
    double center=(begin+end)/2,radius=(end-begin)/2;
    int requested=int(std::ceil(radius/step));int count=std::min(observed<=6?8:4,requested);
    double spacing=count?radius/count:0;
    for(int attempt=0;attempt<=count*2;++attempt) {
        double time=center+(attempt==0?0:((attempt%2)?-1.:1.)*((attempt+1)/2)*spacing);
        if(time+tapDuration>duration)continue;
        InputVariant variant{time,base};variant.inputs.push_back({time,1,1,true});variant.inputs.push_back({time+tapDuration,1,1,false});
        std::stable_sort(variant.inputs.begin(),variant.inputs.end(),[](auto const& a,auto const& b){return a.time<b.time;});
        bool held[2][3]{},valid=true;
        for(auto const& input:variant.inputs) {
            if(!std::isfinite(input.time)||input.time<0||input.time>duration||input.player<1||input.player>2||input.button<1||input.button>3){valid=false;break;}
            if(held[input.player-1][input.button-1]==input.down){valid=false;break;}
            held[input.player-1][input.button-1]=input.down;
        }
        if(valid)out.push_back(std::move(variant));
    }
    return out;
}

}

// Input clock.
namespace editorai::replay {
// Pinned GD exposes the legacy 60-Hz normalized delta on command steps;
// some backends expose seconds. Live replay also checks this against the
// native game clock, so an incompatible cadence cannot silently pass.
struct InputClock {
    double elapsed=0,stepStart=0,minimum=1,maximum=0;
    uint64_t steps=0;
    bool advance(float nativeDelta) {
        double seconds=nativeDelta>.034f?double(nativeDelta)/60.:double(nativeDelta);
        if(!std::isfinite(seconds)||seconds<1./2000||seconds>1./30)return false;
        stepStart=elapsed;elapsed+=seconds;++steps;minimum=std::min(minimum,seconds);maximum=std::max(maximum,seconds);return true;
    }
};
}

// Replay capture.
namespace editorai::replay {
// Times describe requested observations, never inputs or completion evidence.
inline bool captureSchedule(double duration, std::vector<double> requested,
                            std::vector<float>& out, std::string& error) {
    out.clear();error.clear();
    if(!std::isfinite(duration)||duration<.1||duration>180) {
        error="Capture duration must be 0.1..180 seconds.";return false;
    }
    if(requested.empty()) {
        double start=std::min(.1,duration*.1),end=std::min(duration*.9,duration-.0125);
        for(int i=0;i<5;++i)requested.push_back(start+(end-start)*i/4);
    }
    if(requested.size()>8) {error="Choose at most eight native capture times.";return false;}
    double previous=-1;
    for(double time:requested) {
        // Leave a drawn frame before the requested interval is stopped.
        if(!std::isfinite(time)||time<0||time>duration-.0125+1e-8||
           (previous>=0&&time-previous<.0125-1e-8)) {
            error="Capture times must be ordered, at least 0.0125s apart, and between 0 and duration-0.0125. No replay ran.";
            out.clear();return false;
        }
        out.push_back(float(time));previous=time;
    }
    return true;
}
}
