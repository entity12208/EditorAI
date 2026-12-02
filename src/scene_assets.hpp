#pragma once
#include <matjson.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>
namespace editorai::scene::assets {
struct P {double x,y;};
inline std::string str(const matjson::Value& v,const char* key,std::string fallback=""){return v[key].asString().unwrapOr(fallback);}
inline std::string shade(std::string hex,double factor) {
    if(hex.starts_with('#'))hex.erase(0,1);
    if(hex.size()!=6)return "#29536D";
    auto digit=[](char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;};
    constexpr char code[]="0123456789ABCDEF";std::string out="#";
    for(size_t i=0;i<6;i+=2){int a=digit(hex[i]),b=digit(hex[i+1]);if(a<0||b<0)return "#29536D";int n=std::clamp(int(std::round((a*16+b)*factor)),0,255);out+=code[n/16];out+=code[n%16];}
    return out;
}
inline std::string color(const matjson::Value& spec,const matjson::Value& metadata,std::string role) {
    auto raw=role;if(raw.starts_with('#'))raw.erase(0,1);
    bool isHex=raw.size()==6 && std::all_of(raw.begin(),raw.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F');});
    if(isHex)return shade(raw,1);
    const std::array<std::pair<const char*,std::pair<int,const char*>>,8> roles{{
        {"body",{2,"29536D"}},{"shadow",{3,"142B43"}},{"edge",{10,"78DFEC"}},{"accent",{12,"FFCE76"}},
        {"distant",{13,"1A354F"}},{"hazard",{11,"F2FAFF"}},{"background",{1000,"091529"}},{"ground",{1001,"172B42"}}
    }};
    for(auto const& item:roles)if(role==item.first) {
        auto value=spec["palette"][role].asString();if(value)return shade(value.unwrap(),1);
        if(metadata["default_colors"].isArray())for(auto const& c:metadata["default_colors"])if(c["channel"].asInt().unwrapOr(0)==item.second.first)return shade(str(c,"color"),1);
        return "#"+std::string(item.second.second);
    }
    return {};
}
// Original, editable part construction, not downloaded geometry or whole levels.
// All assets lower to the same bounded NoTouch primitives and scene groups.
inline matjson::Value expand(const matjson::Value& input,const matjson::Value& metadata,std::string& error) {
    auto spec=input;if(!input["nodes"].isArray())return spec;
    auto nodes=matjson::Value::array();size_t sourceIndex=0;
    struct Bounds{double x0,y0,x1,y1;};std::map<std::string,Bounds> anchors;
    auto registerBounds=[&](const std::string& group,Bounds b){
        if(group.empty())return;
        if(auto it=anchors.find(group);it!=anchors.end()){auto& a=it->second;a={std::min(a.x0,b.x0),std::min(a.y0,b.y0),std::max(a.x1,b.x1),std::max(a.y1,b.y1)};}
        else anchors[group]=b;
    };
    auto anchorPoint=[](Bounds b,const std::string& where)->P {
        double x=(b.x0+b.x1)/2,y=(b.y0+b.y1)/2;
        if(where=="top")y=b.y1;else if(where=="bottom")y=b.y0;else if(where=="left")x=b.x0;else if(where=="right")x=b.x1;
        return {x,y};
    };
    for(auto const& source:input["nodes"]) {
        auto shape=str(source,"shape");int index=int(sourceIndex++);
        bool asset=shape=="plant"||shape=="arch"||shape=="window"||shape=="lantern"||shape=="rock"||shape=="extrude";
        if(!asset){
            auto node=source;node["__source_node"]=index;nodes.push(node);
            if(shape=="rect"||shape=="panel") {
                double x=source["x"].asDouble().unwrapOr(0),y=source["y"].asDouble().unwrapOr(0),w=source["w"].asDouble().unwrapOr(30),h=source["h"].asDouble().unwrapOr(30);
                auto a=str(source,"anchor","center");if(a=="bottom_left"){x+=w/2;y+=h/2;}else if(a=="top_left"){x+=w/2;y-=h/2;}
                registerBounds(str(source,"group"),{x-w/2,y-h/2,x+w/2,y+h/2});
            }
            continue;
        }
        double x=source["x"].asDouble().unwrapOr(NAN),y=source["y"].asDouble().unwrapOr(NAN);
        double w=source["w"].asDouble().unwrapOr(80),h=source["h"].asDouble().unwrapOr(120);
        if(source.contains("attach_to")) {
            auto parent=str(source,"attach_to"),where=str(source,"attach","top"),own=str(source,"self_attach",shape=="lantern"?"top":"bottom");
            auto known=[](const std::string& s){return s=="top"||s=="bottom"||s=="left"||s=="right"||s=="center";};
            if(source.contains("x")||source.contains("y")||!anchors.contains(parent)||!known(where)||!known(own)) {
                error="Asset attachment at node "+std::to_string(index)+": refer to an earlier named asset/rect/panel group; choose top/bottom/left/right/center and omit x/y.";return {};
            }
            auto target=anchorPoint(anchors.at(parent),where),self=anchorPoint({-w/2,0,w/2,h},own);
            double dx=source["dx"].asDouble().unwrapOr(0),dy=source["dy"].asDouble().unwrapOr(0);
            if(!std::isfinite(dx)||!std::isfinite(dy)){error="Asset attachment offsets must be finite.";return {};}
            x=target.x-self.x+dx;y=target.y-self.y+dy;
        }
        int seed=int(source["seed"].asInt().unwrapOr(index*17+1)&65535);
        if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(w)||!std::isfinite(h)||w<(shape=="extrude"?12:18)||w>900||h<(shape=="extrude"?12:24)||h>360 || source.contains("repeat")) {
            error="Asset node "+std::to_string(index)+": finite x/y and w=18..900,h=24..360 required (extrude accepts w/h from12). Duplicate/edit asset nodes explicitly; repeat applies to primitives only.";return {};
        }
        std::string role=str(source,"color",shape=="plant"?"#39734D":shape=="lantern"?"accent":"body");
        if(role=="hazard"){error="Asset scenery cannot use hazard role.";return {};}
        registerBounds(str(source,"group",shape),{x-w/2,y,x+w/2,y+h});
        auto base=color(spec,metadata,role);
        if(base.empty()){error="Unknown asset color/role at node "+std::to_string(index);return {};}
        auto light=shade(base,1.17),dark=shade(base,.63),shadeMid=shade(base,.82);
        auto add=[&](std::string kind,std::string paint){auto n=matjson::Value::object();n["shape"]=kind;n["color"]=paint;n["group"]=str(source,"group",shape);n["layer"]=str(source,"layer","structure");n["order"]=source["order"].asInt().unwrapOr(0);n["__source_node"]=index;return n;};
        auto points=[](std::vector<P> p){auto list=matjson::Value::array();for(auto v:p){auto pair=matjson::Value::array();pair.push(v.x);pair.push(v.y);list.push(pair);}return list;};
        auto polygon=[&](std::vector<P> p,std::string paint){auto n=add("polygon",paint);n["points"]=points(std::move(p));nodes.push(n);};
        auto beam=[&](P a,P b,double width,std::string paint){auto n=add("beam",paint);n["points"]=points({a,b});n["width"]=width;nodes.push(n);};
        auto rect=[&](double cx,double cy,double width,double height,std::string paint){auto n=add("rect",paint);n["x"]=cx;n["y"]=cy;n["w"]=width;n["h"]=height;nodes.push(n);};
        auto disc=[&](double cx,double cy,double radius,std::string paint){auto n=add("disc",paint);n["x"]=cx;n["y"]=cy;n["radius"]=radius;nodes.push(n);};
        auto curve=[&](std::vector<P> p,double width,double endWidth,std::string paint){auto n=add("curve",paint);n["points"]=points(std::move(p));n["width"]=width;n["end_width"]=endWidth;nodes.push(n);};
        auto noise=[&](){seed=(seed*25173+13849)&65535;return double(seed)/65535.;};
        if(shape=="extrude") {
            double ex=source["depth_x"].asDouble().unwrapOr(12),ey=source["depth_y"].asDouble().unwrapOr(10);
            if((source.contains("depth_x")&&!source["depth_x"].asDouble())||(source.contains("depth_y")&&!source["depth_y"].asDouble())||
               !std::isfinite(ex)||!std::isfinite(ey)||std::abs(ex)>60||std::abs(ey)>60||std::hypot(ex,ey)<3||
               (ex!=0&&std::abs(ex)<3)||(ey!=0&&std::abs(ey)<3)) {
                error="extrude depth_x/depth_y must be finite, each zero or magnitude 3..60u, with nonzero total depth.";return {};
            }
            std::vector<P> front{{-.5,0},{.5,0},{.5,1},{-.5,1}};
            if(source.contains("contour")) {
                auto const& contour=source["contour"];
                if(!contour.isArray()||contour.size()<3||contour.size()>16){error="extrude contour needs 3..16 non-crossing normalized [x,y] points; X=-0.5..0.5,Y=0..1.";return {};}
                front.clear();
                for(auto const& point:contour) {
                    if(!point.isArray()||point.size()!=2||!point[0].asDouble()||!point[1].asDouble()){error="extrude contour points must be numeric pairs.";return {};}
                    double px=point[0].asDouble().unwrap(),py=point[1].asDouble().unwrap();
                    if(!std::isfinite(px)||!std::isfinite(py)||px<-.5||px>.5||py<0||py>1){error="extrude contour uses normalized X=-0.5..0.5,Y=0..1, not world coordinates.";return {};}
                    front.push_back({px,py});
                }
            }
            double area=0;
            for(size_t i=0;i<front.size();++i){auto a=front[i],b=front[(i+1)%front.size()];area+=a.x*b.y-b.x*a.y;}
            if(std::abs(area)<1e-6){error="extrude contour has no area.";return {};}
            double winding=area>0?1:-1;
            auto cross=[](P a,P b,P c){return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);};
            auto onSegment=[&](P a,P b,P p){return std::abs(cross(a,b,p))<1e-8&&p.x>=std::min(a.x,b.x)-1e-8&&p.x<=std::max(a.x,b.x)+1e-8&&p.y>=std::min(a.y,b.y)-1e-8&&p.y<=std::max(a.y,b.y)+1e-8;};
            for(size_t i=0;i<front.size();++i) {
                auto a=front[i],b=front[(i+1)%front.size()];
                if(std::hypot(b.x-a.x,b.y-a.y)<1e-6){error="extrude contour has a repeated vertex/zero edge; omit a repeated closing point.";return {};}
                for(size_t j=i+1;j<front.size();++j) {
                    if(j==(i+1)%front.size()||i==(j+1)%front.size())continue;
                    auto c=front[j],d=front[(j+1)%front.size()];
                    double abC=cross(a,b,c),abD=cross(a,b,d),cdA=cross(c,d,a),cdB=cross(c,d,b);
                    if((abC*abD<0&&cdA*cdB<0)||onSegment(a,b,c)||onSegment(a,b,d)||onSegment(c,d,a)||onSegment(c,d,b)) {
                        error="extrude contour must be simple and non-crossing; non-adjacent edges may not touch. Concave outlines are supported.";return {};
                    }
                }
            }
            for(auto& p:front){p.x=x+p.x*w;p.y=y+p.y*h;}
            // Visible back/side planes project outward from the front polygon.
            // Four shared shade levels bound material-channel use and keep a
            // consistent upper-left light across independently authored parts.
            for(size_t i=0;i<front.size();++i) {
                auto a=front[i],b=front[(i+1)%front.size()];
                P normal{winding*(b.y-a.y),winding*(a.x-b.x)};
                double length=std::hypot(normal.x,normal.y);
                if(normal.x*ex+normal.y*ey<=1e-6)continue;
                double light=(-.6*normal.x+.8*normal.y)/length;
                double factor=light>.65?1.17:light>.2?.82:light>-.2?.63:.5;
                polygon({a,b,{b.x+ex,b.y+ey},{a.x+ex,a.y+ey}},shade(base,factor));
                nodes[nodes.size()-1]["__plane_order"]=0;
            }
            polygon(front,base);nodes[nodes.size()-1]["__plane_order"]=1;
            registerBounds(str(source,"group",shape),{x-w/2+std::min(0.,ex),y+std::min(0.,ey),x+w/2+std::max(0.,ex),y+h+std::max(0.,ey)});
        } else if(shape=="plant") {
            if(w>300||h>300){error="Plant node "+std::to_string(index)+": w/h <=300; use distinct plants for a larger canopy.";return {};}
            int pairs=int(source["leaf_pairs"].asInt().unwrapOr(6));if(pairs<3||pairs>12){error="plant leaf_pairs must be 3..12.";return {};}
            auto species=str(source,"species","broadleaf");if(species!="fern"&&species!="broadleaf"&&species!="reed"){error="plant species is broadleaf, fern or reed.";return {};}
            double bend=(noise()-.5)*w*.3;
            std::vector<P> stem{{x,y},{x-w*.08,y+h*.35},{x+bend,y+h*.7},{x+bend,y+h*.98}};
            curve(stem,std::clamp(w*.07,4.,12.),3,dark);
            if(species=="broadleaf") {
                // Staggered boughs and small rounded leaves, rather than a
                // mirrored stack of long blades that reads as metal shutters.
                auto along=[](std::vector<P> const& p,double t) {
                    double u=1-t;return P{u*u*u*p[0].x+3*u*u*t*p[1].x+3*u*t*t*p[2].x+t*t*t*p[3].x,
                        u*u*u*p[0].y+3*u*u*t*p[1].y+3*u*t*t*p[2].y+t*t*t*p[3].y};
                };
                for(int branch=0;branch<pairs*2;++branch) {
                    int side=branch%2?1:-1;
                    double t=.24+.56*(branch+.15+.65*noise())/(pairs*2);
                    P joint=along(stem,t);
                    double length=std::clamp(std::min(w*.16,h*.16)*(.75+.4*noise()),7.,28.);
                    P end{std::clamp(joint.x+side*w*(.17+.20*noise()),x-w/2+length,x+w/2-length),
                        std::clamp(joint.y+h*(.05+.12*noise()),y+length,y+h-length)};
                    std::vector<P> bough{joint,{joint.x+(end.x-joint.x)*.25,joint.y+h*.07},
                        {joint.x+(end.x-joint.x)*.7,end.y+h*.025},end};
                    double boughLength=0;
                    for(size_t p=1;p<bough.size();++p)boughLength+=std::hypot(bough[p].x-bough[p-1].x,bough[p].y-bough[p-1].y);
                    if(boughLength<3) {
                        // A tiny plant's top joint can be shorter than one
                        // native strip. Keep a connected woody knuckle instead
                        // of emitting an invalid curve or omitting the joint.
                        disc((joint.x+end.x)/2,(joint.y+end.y)/2,3,dark);
                    } else curve(bough,std::clamp(w*.022,3.,6.),3,dark);
                    for(int leaf=0;leaf<2;++leaf) {
                        P foot=leaf?end:along(bough,.58+.15*noise());
                        // Every blade fits the asset bounds despite asymmetric
                        // orientation. Seeded variation remains deterministic.
                        foot.x=std::clamp(foot.x,x-w/2+length,x+w/2-length);
                        foot.y=std::clamp(foot.y,y+length,y+h-length);
                        double angle=side<0?2.25+.65*noise():.25+.65*noise();
                        double breadth=length*(.45+.15*noise());
                        auto point=[&](double forward,double across){return P{foot.x+std::cos(angle)*length*forward-std::sin(angle)*breadth*across,
                            foot.y+std::sin(angle)*length*forward+std::cos(angle)*breadth*across};};
                        std::vector<P> blade{foot,point(.18,.25),point(.48,.5),point(.78,.35),point(1,0),point(.8,-.3),point(.46,-.46),point(.16,-.2)};
                        polygon(blade,(branch+leaf)%3?base:shadeMid);
                        nodes[nodes.size()-1]["__asset_fine_fill"]=true;
                        polygon({blade[0],blade[1],blade[2],blade[3],blade[4],point(.48,0)},light);
                        nodes[nodes.size()-1]["__asset_fine_fill"]=true;
                    }
                }
            } else for(int leaf=0;leaf<pairs;++leaf)for(int side:{-1,1}) {
                double t=.18+.68*(leaf+.12*noise())/pairs,u=1-t;
                P b{u*u*u*stem[0].x+3*u*u*t*stem[1].x+3*u*t*t*stem[2].x+t*t*t*stem[3].x,
                    u*u*u*stem[0].y+3*u*u*t*stem[1].y+3*u*t*t*stem[2].y+t*t*t*stem[3].y};
                double length=w*.46*std::sin(t*3.141592653589793)*(.75+.25*noise());
                double rise=h*(.02+.08*noise()),thick=std::clamp(length*(species=="reed"?.09:species=="fern"?.14:.25),3.,22.);
                P tip{b.x+side*length,b.y+rise};
                if(species=="fern") {
                    // Pinnate fronds: a curved rachis carries small alternating
                    // leaflets. A single long blade looked like a rigid bar.
                    tip.x=b.x+side*length*.84;
                    std::vector<P> frond{b,{b.x+side*length*.25,b.y+rise+8},{b.x+side*length*.65,tip.y+6},tip};
                    curve(frond,3,3,shadeMid);
                    for(int l=1;l<=5;++l) {
                        double q=l/6.,v=1-q;
                        P c{v*v*v*frond[0].x+3*v*v*q*frond[1].x+3*v*q*q*frond[2].x+q*q*q*frond[3].x,
                            v*v*v*frond[0].y+3*v*v*q*frond[1].y+3*v*q*q*frond[2].y+q*q*q*frond[3].y};
                        P tangent{3*v*v*(frond[1].x-frond[0].x)+6*v*q*(frond[2].x-frond[1].x)+3*q*q*(frond[3].x-frond[2].x),
                                  3*v*v*(frond[1].y-frond[0].y)+6*v*q*(frond[2].y-frond[1].y)+3*q*q*(frond[3].y-frond[2].y)};
                        double norm=std::hypot(tangent.x,tangent.y);if(norm<.001)continue;
                        tangent={tangent.x/norm,tangent.y/norm};
                        for(int flank:{-1,1}) {
                            double size=std::clamp(length*.24*(1-q*.55),7.,17.);
                            P end{c.x+(tangent.x*.45-tangent.y*flank)*size,c.y+(tangent.y*.45+tangent.x*flank)*size};
                            P mid{(c.x+end.x)*.5,(c.y+end.y)*.5};
                            double breadth=std::max(2.,size*.2);
                            std::vector<P> blade{c,{mid.x-tangent.x*breadth,mid.y-tangent.y*breadth},end,{mid.x+tangent.x*breadth,mid.y+tangent.y*breadth}};
                            double low=blade[0].y,high=low;for(auto p:blade){low=std::min(low,p.y);high=std::max(high,p.y);}
                            if(high-low<3)beam(c,end,3,flank<0?light:base);
                            else polygon(std::move(blade),flank<0?light:base);
                        }
                    }
                    continue;
                }
                std::vector<P> leafShape{b,{b.x+side*length*.28,b.y+thick},{b.x+side*length*.7,tip.y+thick*.5},tip,{b.x+side*length*.7,tip.y-thick*.55},{b.x+side*length*.25,b.y-thick*.65}};
                polygon(leafShape,side<0?base:shadeMid);
                polygon({b,leafShape[1],leafShape[2],tip},side<0?light:base);
                if(length>=18)beam(b,tip,3,dark);
            }
        } else if(shape=="arch") {
            double post=h*.55,width=std::clamp(source["width"].asDouble().unwrapOr(8),3.,24.);
            beam({x-w/2,y},{x-w/2,y+post},width,base);beam({x+w/2,y},{x+w/2,y+post},width,base);
            double control=y+(h-.25*post)/.75;
            curve({{x-w/2,y+post},{x-w/2,control},{x+w/2,control},{x+w/2,y+post}},width,width,base);
            beam({x-w/2,y+post},{x+w/2,y+post},std::max(3.,width*.6),dark);
            rect(x-w/2,y+5,width*1.6,10,dark);rect(x+w/2,y+5,width*1.6,10,dark);
        } else if(shape=="window") {
            int panes=int(source["panes"].asInt().unwrapOr(3));if(panes<1||panes>6||w/panes<18){error="window panes=1..6 with >=18u per pane.";return {};}
            rect(x,y+h/2,w,h,dark);
            for(int pane=0;pane<panes;++pane){double cx=x-w/2+(pane+.5)*w/panes;
                rect(cx,y+h/2,w/panes-4,h-6,shadeMid);
                beam({cx-w/panes*.25,y+h*.28},{cx+w/panes*.2,y+h*.72},3,light);
                if(pane)rect(x-w/2+pane*w/panes,y+h/2,3,h,base);
            }
            rect(x,y+1.5,w,3,base);rect(x,y+h-1.5,w,3,light);
        } else if(shape=="lantern") {
            double radius=std::clamp(w*.3,6.,24.);
            if(h<radius*2+6){error="lantern h must fit its bulb and hanging cord.";return {};}
            beam({x,y+h},{x,y+radius*2+3},3,dark);
            disc(x,y+radius,radius,dark);disc(x,y+radius,radius*.78,base);disc(x-radius*.18,y+radius*1.15,std::max(3.,radius*.33),light);
            rect(x,y+radius*2+1,w*.65,3,dark);rect(x,y+1.5,w*.65,3,dark);
        } else {
            std::vector<P> outline{{x-w*.5,y},{x-w*(.42+.04*noise()),y+h*.42},{x-w*.22,y+h*(.8+.12*noise())},{x+w*.04,y+h},{x+w*.34,y+h*.72},{x+w*.5,y+h*.25},{x+w*.4,y}};
            polygon(outline,base);polygon({outline[0],outline[1],outline[2],outline[3],{x,y+h*.3}},light);
            polygon({{x,y+h*.3},outline[3],outline[4],outline[5],outline[6]},dark);
        }
        if(nodes.size()>2048){error="Asset expansion exceeds 2048 primitive nodes; simplify the scene.";return {};}
    }
    spec["nodes"]=std::move(nodes);return spec;
}
}
