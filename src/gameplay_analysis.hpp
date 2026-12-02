#pragma once
#include "route_search.hpp"
#include <array>
#include <optional>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

// Gameplay analysis.
// Observable input patterns and bounded local sensitivity, never a star rating.
// The route finder intentionally remains a traversal validator, not a fun optimizer.

namespace editorai::gameplay {
// Time of first arrival at the authored endpoint, not the total time spent
// replaying empty space beyond it. Only monotonic player-1 traversal qualifies;
// reverse/platformer duration needs an explicit completion model.
template<class Samples>
std::optional<double> nativeEndpointTime(Samples const& samples,double end) {
    if(!std::isfinite(end)||end<=0)return {};
    double previousX=0,previousT=0;bool have=false;std::optional<double> crossing;
    for(auto const& sample:samples) {
        if(sample.player!=1)continue;
        double x=sample.x,t=sample.t;
        if(!std::isfinite(x)||!std::isfinite(t)||t<0 || (have&&(x<previousX-.1||t<previousT)))return {};
        if(!crossing && x>=end) {
            if(!have)return {};
            crossing=previousT+(t-previousT)*std::clamp((end-previousX)/std::max(.000001,x-previousX),0.,1.);
        }
        previousX=x;previousT=t;have=true;
    }
    return crossing;
}
// A30u endpoint grid at normal speed spans96ms; tolerate at most100ms
// around the requested window. This applies to measured endpoint arrival,
// never to a longer replay tail beyond the authored endpoint.
inline bool durationWithinTarget(double observed,double minimum,double maximum) {
    return std::isfinite(observed)&&std::isfinite(minimum)&&std::isfinite(maximum)&&minimum>0&&maximum>=minimum&&
        observed>=minimum-.100001&&observed<=maximum+.100001;
}
struct Event { double time; int player=1,button=1; bool down=false; };
struct CadenceWindow { double start=0,end=0; int presses=0,releases=0; };
struct Control {
    int player=1,button=1,presses=0,releases=0,repeatRun=0;
    double heldSeconds=0,longestHold=0,longestPressGap=0;
};
struct Cadence {
    bool valid=false; double duration=0; std::vector<Control> controls;
    std::vector<CadenceWindow> windows;
    std::string report() const {
        if(!valid)return "INPUT CADENCE unavailable: invalid or out-of-order events/interval.\n";
        std::ostringstream out;out.imbue(std::locale::classic());out<<std::fixed<<std::setprecision(2);
        out<<"INPUT CADENCE across "<<duration<<"s (observations, NOT a star rating or fun score):\n";
        if(controls.empty())out<<"No delivered input changes in this interval.\n";
        for(auto const& c:controls)out<<"P"<<c.player<<" button "<<c.button<<": "<<c.presses
            <<" presses, "<<c.releases<<" releases; held "<<100*c.heldSeconds/duration
            <<"%; longest hold "<<c.longestHold<<"s; longest interval without a new press "
            <<c.longestPressGap<<"s; longest run of near-equal inter-press spacings "<<c.repeatRun<<".\n";
        for(auto const& w:windows)out<<"t="<<w.start<<".."<<w.end<<"s: "<<w.presses<<" presses / "<<w.releases<<" releases\n";
        out<<"A held cube can auto-jump repeatedly: jump count is not press count. Compare deliberate input motifs, release control and recovery to the song/brief. Lulls and repetition can be intentional; do not repair them with random hazards. Counts do not measure timing tolerance.\n";
        return out.str();
    }
};
inline Cadence cadence(const std::vector<Event>& events,double duration) {
    Cadence out;out.duration=duration;
    if(!std::isfinite(duration)||duration<=0||duration>180||events.size()>100000)return out;
    std::array<bool,6> used{},held{};
    std::array<double,6> since{},lastPress{},previousGap{};
    std::array<int,6> runs{};
    std::array<Control,6> controls{};
    double width=std::max(4.,std::ceil(duration/24.));
    for(double t=0;t<duration;t+=width)out.windows.push_back({t,std::min(t+width,duration)});
    double last=0;
    for(auto const& e:events) {
        if(!std::isfinite(e.time)||e.time<last||e.time<0||e.time>duration||e.player<1||e.player>2||e.button<1||e.button>3)return out;
        last=e.time;size_t i=size_t((e.player-1)*3+e.button-1);
        if(held[i]==e.down)continue; // unchanged state is not a new action
        auto& c=controls[i];c.player=e.player;c.button=e.button;used[i]=true;
        auto& w=out.windows[std::min(size_t(e.time/width),out.windows.size()-1)];
        if(e.down) {
            ++c.presses;++w.presses;since[i]=e.time;
            c.longestPressGap=std::max(c.longestPressGap,e.time-lastPress[i]);
            if(c.presses>1) {
                double gap=e.time-lastPress[i];
                runs[i]=c.presses>2&&std::abs(gap-previousGap[i])<=std::max(.025,previousGap[i]*.05)?runs[i]+1:1;
                c.repeatRun=std::max(c.repeatRun,runs[i]);previousGap[i]=gap;
            }
            lastPress[i]=e.time;
        } else {
            ++c.releases;++w.releases;
            c.heldSeconds+=e.time-since[i];c.longestHold=std::max(c.longestHold,e.time-since[i]);
        }
        held[i]=e.down;
    }
    for(size_t i=0;i<6;++i)if(used[i]) {
        auto& c=controls[i];
        if(held[i]) {c.heldSeconds+=duration-since[i];c.longestHold=std::max(c.longestHold,duration-since[i]);}
        c.longestPressGap=std::max(c.longestPressGap,duration-lastPress[i]);out.controls.push_back(c);
    }
    out.valid=true;return out;
}

struct TimingWindow {
    int tick=0,earlyTicks=0,lateTicks=0;
    bool down=false,earlyBound=false,lateBound=false,truncated=false;
};
struct TimingStudy {
    bool valid=false,cancelled=false,budget=false;
    float dt=1.f/240.f;
    int totalEvents=0;std::vector<TimingWindow> windows;
    std::string report() const {
        std::ostringstream out;out.imbue(std::locale::classic());out<<std::fixed<<std::setprecision(1);
        out<<"LOCAL ESTIMATED INPUT TOLERANCE: ";
        if(!valid) {out<<(cancelled?"cancelled":budget?"analysis budget exceeded":"unavailable: baseline sequence/configuration did not validate")<<". No difficulty conclusion.\n";return out.str();}
        out<<windows.size()<<" sampled changes of "<<totalEvents<<"; contiguous 8.3ms offsets up to +/-200ms, one event changed at a time, other inputs fixed, at most 3s of downstream collision checks.\n";
        for(auto const& w:windows)out<<std::setprecision(3)<<"t="<<w.tick*dt<<"s "<<(w.down?"press":"release")
            <<std::setprecision(1)<<": early "<<w.earlyTicks*dt*1000<<"ms"<<(w.earlyBound?" (search/order boundary)":"")
            <<", late "<<w.lateTicks*dt*1000<<"ms"<<(w.lateBound?" (search/order boundary)":"")
            <<(w.truncated?"; horizon ends at region boundary":"")<<"\n";
        out<<"These local rectangular-collision estimates are NOT native timing windows, a guarantee of downstream recovery, an intended click score or a star rating. Nearby unsampled timings may differ. Probe tight/asymmetric cases in actual GD; do not make every input tighter merely to increase difficulty.\n";
        return out.str();
    }
};
// Separate bounded sensitivity pass; it never changes the successful input route.
inline TimingStudy timingStudy(const std::vector<route::Box>& boxes,const std::vector<route::Input>& inputs,
    float x0,float x1,float floor,float startY,const route::Profile& p={},const std::atomic_bool* cancelled=nullptr) {
    TimingStudy out;out.dt=p.dt;out.totalEvents=int(inputs.size());
    auto aborted=[&]{if(cancelled&&cancelled->load()){out.cancelled=true;return true;}return false;};
    if(!std::isfinite(x0)||!std::isfinite(x1)||!std::isfinite(floor)||!std::isfinite(startY)||
       !std::isfinite(p.dt)||p.dt<=0||!std::isfinite(p.speed)||p.speed<=0||x1<=x0||
       inputs.size()>5000||boxes.size()>250000||!std::isfinite(p.half)||p.half<=0||
       !std::isfinite(p.gravity)||!std::isfinite(p.jump))return out;
    double needed=(double(x1)-x0)/p.speed/p.dt;
    if(!std::isfinite(needed)||needed>48000) {out.budget=true;return out;}
    std::vector<float> xs{x0};
    while(xs.back()<x1&&xs.size()<=48000) {
        float next=xs.back()+p.speed*p.dt;if(next<=xs.back())return out;xs.push_back(next);
    }
    if(xs.back()<x1){out.budget=true;return out;}
    int ticks=int(xs.size()-1),previous=-1;bool held=false;
    for(auto const& e:inputs) {
        if(e.tick<=previous||e.tick<0||e.tick>=ticks||e.held==held)return out;
        previous=e.tick;held=e.held;
    }
    std::vector<std::vector<route::Box>> active(ticks);
    size_t entries=0;
    for(auto const& b:boxes) {
        if(aborted())return out;
        if(!std::isfinite(b.x)||!std::isfinite(b.y)||!std::isfinite(b.halfW)||!std::isfinite(b.halfH)||b.halfW<0||b.halfH<0)return out;
        int first=std::max(0,int(std::lower_bound(xs.begin(),xs.end(),b.x-b.halfW-p.half)-xs.begin())-1);
        int end=std::min(ticks,int(std::upper_bound(xs.begin(),xs.end(),b.x+b.halfW+p.half)-xs.begin()));
        if(end>first)entries+=size_t(end-first);
        if(entries>3000000){out.budget=true;return out;}
        for(int tick=first;tick<end;++tick)active[tick].push_back(b);
    }
    // advance() expects left-edge ordering even when boxes are differently sized.
    for(auto& list:active)std::sort(list.begin(),list.end(),[](auto const& a,auto const& b){return a.x-a.halfW<b.x-b.halfW;});
    std::vector<route::State> states(ticks+1);states[0].y=startY;
    states[0].grounded=std::abs(startY-floor-p.half)<.01f;
    size_t cursor=0;held=false;
    for(int tick=0;tick<ticks;++tick) {
        if(aborted())return out;
        if(cursor<inputs.size()&&inputs[cursor].tick==tick)held=inputs[cursor++].held;
        states[tick+1]=states[tick];
        if(!route::advance(states[tick+1],held,xs[tick],xs[tick+1],floor,active[tick],p))return out;
    }
    int radius=std::min(48,int(.2/p.dt+.01)),step=std::max(1,int(std::round((1./120)/p.dt)));
    int count=std::min(12,int(inputs.size()));
    for(int sample=0;sample<count;++sample) {
        if(aborted())return out;
        size_t i=count==1?0:size_t(sample)*(inputs.size()-1)/size_t(count-1);
        auto const& e=inputs[i];TimingWindow w;w.tick=e.tick;w.down=e.held;
        int earliest=i?inputs[i-1].tick+1:0,latest=i+1<inputs.size()?inputs[i+1].tick-1:ticks-1;
        int start=std::max(0,e.tick-radius),end=std::min(ticks,e.tick+int(std::ceil(3./p.dt)));
        w.truncated=end==ticks;
        auto survives=[&](int shifted) {
            auto state=states[start];bool down=state.held;
            size_t c=size_t(std::lower_bound(inputs.begin(),inputs.end(),start,[](auto const& input,int t){return input.tick<t;})-inputs.begin());
            for(int tick=start;tick<end;++tick) {
                if(aborted())return false;
                // Input order never changes; only this event's tick moves.
                if(c<inputs.size()&&(c==i?shifted:inputs[c].tick)==tick)down=inputs[c++].held;
                if(!route::advance(state,down,xs[tick],xs[tick+1],floor,active[tick],p))return false;
            }
            return true;
        };
        for(int sign:{-1,1}) {
            int passed=0;bool bound=true;
            for(int shift=step;shift<=radius;shift+=step) {
                int at=e.tick+sign*shift;if(at<earliest||at>latest)break;
                if(!survives(at)) {bound=false;break;}passed=shift;
            }
            if(out.cancelled)return out;
            if(sign<0){w.earlyTicks=passed;w.earlyBound=bound;}else{w.lateTicks=passed;w.lateBound=bound;}
        }
        out.windows.push_back(w);
    }
    out.valid=true;return out;
}
} // namespace editorai::gameplay

// Input score.
namespace editorai::gameplay {
struct ScoreStudy {route::Result route;std::string report;};
// Evaluate the author's rhythm without replacing it with the search's cheapest
// controls. Same conservative static-cube model and unsupported-mode boundary.
inline ScoreStudy studyScore(std::vector<route::Box> boxes,std::vector<route::Input> inputs,
    float x0,float x1,float floor,float startY,const route::Profile& profile={},
    const std::atomic_bool* cancelled=nullptr) {
    ScoreStudy out;auto& r=out.route;r.reachedX=x0;
    if(!std::isfinite(x0)||!std::isfinite(x1)||!std::isfinite(floor)||!std::isfinite(startY)||
       x1<=x0||x1-x0>60000||inputs.size()>5000||boxes.size()>250000||
       !std::isfinite(profile.dt)||profile.dt<=0||!std::isfinite(profile.speed)||profile.speed<=0||
       !std::isfinite(profile.half)||profile.half<=0||!std::isfinite(profile.jump)||
       !std::isfinite(profile.gravity)||std::abs(startY-floor-profile.half)>.01f)return out;
    for(auto const& b:boxes)if(!std::isfinite(b.x)||!std::isfinite(b.y)||
       !std::isfinite(b.halfW)||!std::isfinite(b.halfH)||b.halfW<0||b.halfH<0)return out;
    double ticksNeeded=std::ceil(double(x1-x0)/profile.speed/profile.dt)+2;
    if(ticksNeeded>48000){r.status=route::Status::Budget;return out;}
    int previous=-1;bool held=false;
    for(auto const& input:inputs) {
        if(input.tick<=previous||input.tick<0||input.tick*profile.dt>(x1-x0)/profile.speed||input.held==held)return out;
        held=input.held;previous=input.tick;
    }
    std::sort(boxes.begin(),boxes.end(),[](auto const& a,auto const& b){return a.x-a.halfW<b.x-b.halfW;});
    route::State state;state.y=startY;state.grounded=true;
    r.inputs=inputs;r.path.push_back({x0,startY});
    std::ostringstream report;report.imbue(std::locale::classic());report<<std::fixed<<std::setprecision(3);
    report<<"AUTHORED INPUT SCORE: supplied timing is preserved; no minimum-input search ran.\n";
    float x=x0,apex=startY;int takeoff=-1,jumps=0,airPresses=0;bool automatic=false;
    size_t cursor=0,first=0;held=false;
    for(int tick=0;tick<int(ticksNeeded)&&x<x1;++tick) {
        if(cancelled&&cancelled->load()){r.status=route::Status::Budget;out.report=report.str();return out;}
        bool wasHeld=held;
        if(cursor<inputs.size()&&inputs[cursor].tick==tick)held=inputs[cursor++].held;
        if(held&&!wasHeld&&!state.grounded) {
            if(airPresses++<16)report<<"Airborne press at t="<<tick*profile.dt<<"s X="<<x<<" has no normal-cube air-jump effect. Orbs require native tests, not this model.\n";
        }
        bool launches=held&&state.grounded;
        if(launches) {
            takeoff=tick;apex=state.y;automatic=wasHeld;
            if(jumps++<32)report<<"Jump "<<jumps<<" takeoff t="<<tick*profile.dt<<" X="<<x<<" centerY="<<state.y<<(automatic?" (automatic held repeat)":" (deliberate fresh press)")<<"\n";
        }
        float next=x+profile.speed*profile.dt;
        while(first<boxes.size()&&boxes[first].x+boxes[first].halfW<x-profile.half)++first;
        std::vector<route::Box> active;
        for(size_t i=first;i<boxes.size()&&boxes[i].x-boxes[i].halfW<=next+profile.half;++i)active.push_back(boxes[i]);
        ++r.explored;
        if(!route::advance(state,held,x,next,floor,active,profile)) {
            r.status=route::Status::Exhausted;
            report<<"Predicted collision near t="<<(tick+1)*profile.dt<<"s X="<<next<<" Y="<<state.y<<"; repair the authored approach/landing. This conservative rectangular prediction is not native death evidence.\n";
            out.report=report.str();return out;
        }
        x=next;r.reachedX=x;apex=std::max(apex,state.y);
        if(tick%4==0)r.path.push_back({x,state.y});
        if(takeoff>=0&&state.grounded) {
            if(jumps<=32)report<<"  Landing t="<<(tick+1)*profile.dt<<" X="<<x<<" centerY="<<state.y<<" apexY="<<apex<<" flight="<<(tick+1-takeoff)*profile.dt<<"s\n";
            takeoff=-1;
        }
    }
    r.status=x>=x1?route::Status::Predicted:route::Status::Budget;
    if(takeoff>=0)report<<"Observation ends airborne: landing/recovery beyond this region was not checked.\n";
    report<<"Estimated normal jumps="<<jumps<<", ineffective airborne presses="<<airPresses<<". This is a static normal 1x cube sketch, not native verification, a fun score, a difficulty rating or support for pads/orbs/modes.\n";
    out.report=report.str();return out;
}
}
