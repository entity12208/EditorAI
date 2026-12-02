#pragma once
// Candidate walls around an AUTHORED, actually observed flight. No inferred
// ship/wave/UFO/swing physics and no replacement input solver. Native replay
// remains mandatory after placement; a protected sample envelope is not a clear.
#include <algorithm>
#include <cmath>
#include <deque>
#include <string>
#include <vector>

namespace editorai::corridor {
struct Spec {
    double begin=0,end=0,margin=12,spacing=30,floorMinimum=90;
    int side=0; //0 both,1 lower only,2 upper only,3 upper + selected lower gates
    int hazardColor=1002,bodyColor=1;
    std::vector<double> gateTimes; // empty side3 is a read-only guide
};
struct Placement {int id=1;double x=0,y=0,scaleX=1,rotation=0;int color=1;double scaleY=1;};
struct Cell {double x=0,low=0,high=0,pathLow=0,pathHigh=0;};
struct Gate {double time=0,x=0,minimumPathY=0;size_t column=0;};
struct Result {
    bool ok=false,guideOnly=false;std::string error;int mode=-1;size_t samples=0;
    double x0=0,x1=0,minimumY=0,maximumY=0;
    std::vector<Placement> objects;std::vector<Cell> cells;
    std::vector<Gate> gateCandidates,selectedGates;
};
inline bool flightMode(int mode){return mode==1||mode==3||mode==4||mode==7;}
template<class Session>
Result compile(Session const& session,Spec const& spec) {
    Result out;
    auto fail=[&](std::string error){out.error=std::move(error);out.objects.clear();out.cells.clear();out.gateCandidates.clear();out.selectedGates.clear();return out;};
    if(session.traceRevision!=session.draftRevision||session.traceActive||session.traceDied||session.traceReset||
       session.traceTruncated||session.traceDamageIgnored||session.traceDiagnostic||!session.traceReplayCommands)
        return fail("Need a successful, current-revision intended native replay. A surviving prefix is enough for a contained phrase; failed/diagnostic/stale paths cannot author its walls.");
    if(!std::isfinite(spec.begin)||!std::isfinite(spec.end)||spec.begin<0||spec.end-spec.begin<.35||spec.end>180||
       !std::isfinite(spec.margin)||spec.margin<4||spec.margin>90||!std::isfinite(spec.spacing)||spec.spacing<15||spec.spacing>60||
       !std::isfinite(spec.floorMinimum)||spec.floorMinimum<90||spec.floorMinimum>50000||spec.side<0||spec.side>3||
       spec.gateTimes.size()>8||(spec.side!=3&&!spec.gateTimes.empty())||
       spec.hazardColor<1||spec.hazardColor>1015||spec.bodyColor<1||spec.bodyColor>1015)
        return fail("Invalid corridor interval/settings: duration>=.35s within0..180, margin4..90u, spacing15..60u, side0/1/2/3, at most8 gated times, and real color channels required.");
    double lastGate=-1;
    for(double t:spec.gateTimes){
        if(!std::isfinite(t)||t<spec.begin||t>spec.end||t<=lastGate)return fail("gate_times must be finite, strictly increasing times inside the observed flight interval.");
        lastGate=t;
    }
    struct Point{double t,x,y;};std::vector<Point> path;
    for(auto const& sample:session.playPhysicsTrace) {
        if(sample.t<spec.begin||sample.t>spec.end)continue;
        if(sample.player!=1)return fail("Dual/player2 flight needs explicit coupled gameplay; choose a player1-only interval.");
        if(!std::isfinite(sample.t)||!std::isfinite(sample.x)||!std::isfinite(sample.y)||!std::isfinite(sample.size)||
           std::abs(sample.x)>250000||std::abs(sample.y)>50000||std::abs(sample.size-1)>.01||!flightMode(sample.mode))
            return fail("Choose full-size ship/UFO/wave/swing flight with finite native observations; mini, other modes and unobserved states are not guessed.");
        if(out.mode<0)out.mode=sample.mode;
        if(out.mode!=sample.mode)return fail("Split the corridor at mode transitions. Keep portal entry/exit buffers instead of placing walls across them.");
        if(!path.empty()) {
            auto const& previous=path.back();
            if(sample.t<=previous.t||sample.t-previous.t>.020001||sample.x<previous.x-.001||
               sample.x-previous.x>12||std::abs(sample.y-previous.y)>12)
                return fail("Native flight must move forward with dense command samples (<=20ms, <=12u steps). No interpolation across reverse, teleports, pauses or missing data.");
        }
        path.push_back({sample.t,sample.x,sample.y});
        if(path.size()>90000)return fail("Native path exceeds the bounded observation budget.");
    }
    if(path.size()<3||path.front().t>spec.begin+.012501||path.back().t<spec.end-.012501)
        return fail("The observed native command path does not cover this complete time interval. Replay the intended score through its end first.");
    // A conservative full-size body envelope, not a claimed native hitbox.
    // Include adjacent columns via horizontal Minkowski expansion. Eight units
    // pad the dense sampled bounds; final native collision/controls decide.
    constexpr double body=22,pad=8;
    double reach=body+spec.spacing*.5;
    double first=std::ceil((path.front().x+reach)/spec.spacing)*spec.spacing;
    double last=std::floor((path.back().x-reach)/spec.spacing)*spec.spacing;
    double count=std::floor((last-first)/spec.spacing+.00001)+1;
    if(!std::isfinite(count)||count<3||count>512)
        return fail("Choose a flight span fitting3..512 wall columns after entry/exit buffers. Split long sections into named phrases; short intervals need a wider observed path.");
    out.x0=first-spec.spacing*.5;out.x1=last+spec.spacing*.5;out.samples=path.size();
    out.minimumY=out.maximumY=path.front().y;
    for(auto const& p:path){out.minimumY=std::min(out.minimumY,p.y);out.maximumY=std::max(out.maximumY,p.y);}
    std::deque<size_t> minima,maxima;size_t add=0;
    for(int column=0;column<int(count);++column) {
        double x=first+column*spec.spacing,lo=x-reach,hi=x+reach;
        while(add<path.size()&&path[add].x<=hi+.001) {
            while(!minima.empty()&&path[minima.back()].y>=path[add].y)minima.pop_back();
            while(!maxima.empty()&&path[maxima.back()].y<=path[add].y)maxima.pop_back();
            minima.push_back(add);maxima.push_back(add);++add;
        }
        while(!minima.empty()&&path[minima.front()].x<lo-.001)minima.pop_front();
        while(!maxima.empty()&&path[maxima.front()].x<lo-.001)maxima.pop_front();
        if(minima.empty()||maxima.empty())return fail("Missing swept observations for a wall column; no partial geometry emitted.");
        double low=path[minima.front()].y,high=path[maxima.front()].y;
        double lowerTip=low-body-pad-spec.margin,upperTip=high+body+pad+spec.margin;
        // Reserve at least30u of lower backing above the declared ground. Never clamp/shift a whole
        // layout to hide an underground wall; ask for the intended flight.
        if(spec.side<2&&lowerTip-60<spec.floorMinimum)
            return fail("Lower wall at X="+std::to_string(x)+" uses native sample t="+std::to_string(path[minima.front()].t)+"s, player Y="+std::to_string(low)+"; lower wall/backing above declared ground needs Y>="+std::to_string(spec.floorMinimum+60+body+pad+spec.margin)+" with this margin. Lift/shape that observed flight or select an appropriate interval; upper-only leaves floor bypasses to test. No underground geometry or silent shift emitted.");
        if(upperTip+60>50000)return fail("Upper wall exceeds the coordinate guard; nothing emitted.");
        out.cells.push_back({x,lowerTip,upperTip,low,high});
    }
    std::vector<bool> lower(out.cells.size(),spec.side<2);
    if(spec.side==3) {
        std::vector<Gate> eligible;
        for(size_t i=1;i+1<out.cells.size();++i){
            double y=std::min({out.cells[i-1].pathLow,out.cells[i].pathLow,out.cells[i+1].pathLow});
            if(y-body-pad-spec.margin-60<spec.floorMinimum)continue;
            auto it=std::lower_bound(path.begin(),path.end(),out.cells[i].x,[](auto const& p,double x){return p.x<x;});
            if(it==path.end())continue;
            if(it!=path.begin()&&std::abs((it-1)->x-out.cells[i].x)<std::abs(it->x-out.cells[i].x))--it;
            eligible.push_back({it->t,out.cells[i].x,y,i});
        }
        if(eligible.empty())return fail("No three-column lower gate fits this flight above the declared ground. Lift/shape the intended flight and replay it, or choose a higher subinterval. No underground geometry or automatic shift emitted.");
        size_t count=std::min<size_t>(16,eligible.size());
        for(size_t i=0;i<count;++i)out.gateCandidates.push_back(eligible[count==1?0:i*(eligible.size()-1)/(count-1)]);
        if(spec.gateTimes.empty()){out.ok=true;out.guideOnly=true;return out;}
        for(double t:spec.gateTimes){
            auto it=std::min_element(eligible.begin(),eligible.end(),[&](auto const& a,auto const& b){return std::abs(a.time-t)<std::abs(b.time-t);});
            if(std::abs(it->time-t)>.125)return fail("A selected gate time has no safe measured three-column window within125ms. Inspect the read-only gate guide and choose its reported times; geometry is not interpolated across low flight.");
            if(!out.selectedGates.empty()&&it->column<=out.selectedGates.back().column+4)
                return fail("Selected gates overlap or have less than two empty columns between them. Choose separated musical accents; nothing emitted.");
            out.selectedGates.push_back(*it);
            for(size_t i=it->column-1;i<=it->column+1;++i)lower[i]=true;
        }
    }
    for(size_t i=0;i<out.cells.size();++i) {
        auto const& c=out.cells[i];double upper=c.high;
        for(size_t neighbor=(i?i-1:i);neighbor<=std::min(i+1,out.cells.size()-1);++neighbor) {
            upper=std::max(upper,out.cells[neighbor].high);
        }
        // Shared backing overlap keeps steep UFO/swing changes connected;
        // geometry grows away from the protected path, never into it.
        double lowTop=c.low-30,lowBottom=spec.floorMinimum,highBottom=c.high+30,highTop=upper+60;
        if(highTop-highBottom>300)return fail("Upper backing would exceed native application scale10; shorten/moderate the steep flight or reduce spacing.");
        // Connect lower structures to the declared floor, closing the obvious
        // beneath-wall bypass. Tile tall backing within actual native scale10.
        int lowerTiles=int(std::ceil((lowTop-lowBottom)/300));
        size_t extra=(lower[i]?1+lowerTiles:0)+(spec.side!=1?2:0);
        if(out.objects.size()+extra>2048)return fail("Ground-connected backing exceeds2048 objects; split into shorter named flight phrases.");
        if(lower[i]) {
            out.objects.push_back({8,c.x,c.low-15,spec.spacing/30,0,spec.hazardColor});
            double height=(lowTop-lowBottom)/lowerTiles;
            for(int tile=0;tile<lowerTiles;++tile)out.objects.push_back({1,c.x,lowBottom+(tile+.5)*height,spec.spacing/30,0,spec.bodyColor,height/30});
        }
        if(spec.side!=1) {
            out.objects.push_back({8,c.x,c.high+15,spec.spacing/30,180,spec.hazardColor});
            out.objects.push_back({1,c.x,(highTop+highBottom)*.5,spec.spacing/30,0,spec.bodyColor,(highTop-highBottom)/30});
        }
    }
    out.ok=true;return out;
}
}
