#pragma once
#include "replay_input.hpp"
#include <string>
#include <vector>

namespace editorai::evidence {
struct MechanicRequirement {
    std::string event;
    int count=1,player=1;
    double start=0,end=180;
    bool freshPress=false;
    double x0=-1e7,x1=1e7,y0=-1e7,y1=1e7;
};
inline bool valid(MechanicRequirement const& r) {
    auto event=replay::canonicalMechanic(r.event);
    return !event.empty()&&event!="!unknown"&&r.count>=1&&r.count<=512&&
        r.player>=1&&r.player<=2&&std::isfinite(r.start)&&std::isfinite(r.end)&&
        r.start>=0&&r.end>r.start&&r.end<=180&&(!r.freshPress||event=="normal jump")&&
        std::isfinite(r.x0)&&std::isfinite(r.x1)&&std::isfinite(r.y0)&&std::isfinite(r.y1)&&
        r.x0>=-1e7&&r.x1<=1e7&&r.y0>=-1e7&&r.y1<=1e7&&r.x0<=r.x1&&r.y0<=r.y1;
}
// This is an association with a delivered native replay command, not a new
// invented game event. Long holds and automatic landing repeats do not qualify.
template<class Session,class Mechanic>
bool freshJumpPress(Session const& s,Mechanic const& event) {
    if(!s.traceReplayCommands||replay::canonicalMechanic(event.name)!="normal jump")return false;
    auto it=std::upper_bound(s.playInputs.begin(),s.playInputs.end(),event.time+1e-6,
        [](double t,auto const& input){return t<input.time;});
    while(it!=s.playInputs.begin()) {
        auto const& input=*--it;
        if(input.player==event.player&&input.button==1)
            return input.down&&event.time-input.time>=-1e-6&&event.time-input.time<=.025;
    }
    return false;
}
template<class Session>
std::string unmet(Session const& s,std::vector<MechanicRequirement> const& requirements) {
    std::string issues;
    if(requirements.empty())return issues;
    bool usable=s.traceRevision==s.draftRevision&&!s.traceActive&&!s.traceDied&&!s.traceReset&&
        !s.traceTruncated&&!s.traceDamageIgnored&&s.traceMechanicsRecorded&&!s.traceMechanicsTruncated;
    for(auto const& required:requirements) {
        if(!valid(required)){issues+="Invalid stored native mechanic requirement; inspect and correct it.\n";continue;}
        auto name=replay::canonicalMechanic(required.event);int count=0;
        if(usable)for(auto const& event:s.playMechanics)
            if(event.player==required.player&&event.time>=required.start&&event.time<=required.end&&
               event.x>=required.x0&&event.x<=required.x1&&event.y>=required.y0&&event.y<=required.y1&&
               replay::canonicalMechanic(event.name)==name&&(!required.freshPress||freshJumpPress(s,event)))++count;
        if(count<required.count)issues+="Required native interaction: P"+std::to_string(required.player)+" "+name+
            (required.freshPress?" associated with a fresh delivered press (not held repeats)":"")+
            " >="+std::to_string(required.count)+" during "+std::to_string(required.start)+".."+std::to_string(required.end)+
            "s"+((required.x0!=-1e7||required.x1!=1e7)?" within player-center X="+std::to_string(required.x0)+".."+std::to_string(required.x1):"")+
            ((required.y0!=-1e7||required.y1!=1e7)?" within player-center Y="+std::to_string(required.y0)+".."+std::to_string(required.y1):"")+
            "; "+(usable?std::to_string(count)+" recorded":"no qualifying current event log")+".\n";
    }
    return issues;
}
}
