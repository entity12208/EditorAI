#pragma once
// Initial native material state only. This never evaluates triggers, group
// opacity, player colors or the runtime camera. Callers must retain that label.
#include "reference_study.hpp"
#include <array>
#include <functional>
#include <limits>
#include <set>
namespace editorai::reference {
// RingObject inherits EffectGameObject: class membership alone cannot tell
// whether a sprite is an invisible editor marker. Keep visible orbs/pads/portals.
inline bool editorOnlyTriggerName(std::string_view name) {
    return name=="trigger"||name.starts_with("trigger_")||name.ends_with("_trigger");
}
struct HSV {
    float h=0,s=1,v=1;
    bool absoluteS=false,absoluteV=false;
};
inline bool parseHSV(std::string_view text,HSV& out) {
    if(text.empty()||text.size()>128)return false;
    std::array<double,5> values{};size_t at=0;
    for(size_t i=0;i<5;++i) {
        auto end=text.find('a',at);
        if((i<4&&end==text.npos)||(i==4&&end!=text.npos))return false;
        if(end==text.npos)end=text.size();
        values[i]=numeric(text.substr(at,end-at),std::numeric_limits<double>::quiet_NaN());
        if(!std::isfinite(values[i]))return false;
        at=end+1;
    }
    if(std::abs(values[0])>36000||std::abs(values[1])>100||std::abs(values[2])>100||
       (values[3]!=0&&values[3]!=1)||(values[4]!=0&&values[4]!=1))return false;
    out={float(values[0]),float(values[1]),float(values[2]),values[3]==1,values[4]==1};return true;
}
struct Material {
    std::array<unsigned char,3> rgb{255,255,255};
    double opacity=1;
    bool blending=false,known=false;
};
class InitialPalette {
public:
    using Transform=std::function<std::array<unsigned char,3>(std::array<unsigned char,3>,HSV)>;
private:
    std::map<int,matjson::Value> entries;
    std::map<int,Material> cache;
    std::set<int> visiting;
    Transform transform;
    static double number(const matjson::Value& v,double fallback=0) {
        auto d=v.asDouble();return d&&std::isfinite(d.unwrap())?d.unwrap():fallback;
    }
    Material resolve(int channel,size_t depth) {
        if(channel==1010)return {{0,0,0},1,false,true};
        if(channel==1011)return {{255,255,255},1,false,true};
        if(auto it=cache.find(channel);it!=cache.end())return it->second;
        if(depth>=32||visiting.contains(channel)||!entries.contains(channel))return {};
        visiting.insert(channel);const auto& entry=entries.at(channel);Material out;
        auto color=entry["color"].asString();
        if(color&&color.unwrap().size()==7&&color.unwrap()[0]=='#') {
            out.known=true;
            for(size_t i=0;i<3;++i) {
                unsigned value=0;
                for(size_t j=0;j<2;++j) {
                    char c=color.unwrap()[1+i*2+j];int n=c>='0'&&c<='9'?c-'0':c>='A'&&c<='F'?c-'A'+10:c>='a'&&c<='f'?c-'a'+10:-1;
                    if(n<0){out.known=false;break;}value=value*16+unsigned(n);
                }
                out.rgb[i]=static_cast<unsigned char>(value);
            }
        }
        out.opacity=std::clamp(number(entry["opacity"],1),0.,1.);
        out.blending=positive(entry["blending"]);
        int copy=int(std::clamp(number(entry["copy_channel"]),0.,1014.));
        if(copy) {
            auto source=resolve(copy,depth+1);out.rgb=source.rgb;out.known=source.known;
            if(positive(entry["copy_opacity"]))out.opacity=source.opacity;
            if(auto raw=entry["copy_hsv"].asString();raw&&!raw.unwrap().empty()) {
                HSV hsv;if(parseHSV(raw.unwrap(),hsv))out.rgb=transform(out.rgb,hsv);else out.known=false;
            }
        } else if(number(entry["player_color"],-1)>0)out.known=false;
        visiting.erase(channel);cache[channel]=out;return out;
    }
public:
    InitialPalette(const matjson::Value& colors,Transform apply):transform(std::move(apply)) {
        if(!colors.isArray())return;
        for(auto const& color:colors) {
            if(entries.size()>=1015)break;
            double channel=number(color["channel"],-1);
            if(channel>=0&&channel<=1014&&std::floor(channel)==channel)entries[int(channel)]=color;
        }
    }
    Material get(int channel){return resolve(channel,0);}
    Material object(int channel,const matjson::Value& rawHSV) {
        auto out=get(channel);
        if(auto raw=rawHSV.asString();raw&&!raw.unwrap().empty()) {
            HSV hsv;if(parseHSV(raw.unwrap(),hsv))out.rgb=transform(out.rgb,hsv);else out.known=false;
        }
        return out;
    }
};
} // namespace editorai::reference
