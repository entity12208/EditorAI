#pragma once
// Native reference records remain data. No object is imported into the editor.
#include <matjson.hpp>
#include <algorithm>
#include <atomic>

#include <cmath>
#include <map>
#include <string>
#include <string_view>
#include <vector>
namespace editorai::reference {
inline std::map<std::string,std::string> pairs(std::string_view text,char separator) {
    std::map<std::string,std::string> out;size_t at=0;
    while(at<text.size()) {
        size_t middle=text.find(separator,at);if(middle==text.npos)break;
        size_t end=text.find(separator,middle+1);if(end==text.npos)end=text.size();
        out[std::string(text.substr(at,middle-at))]=std::string(text.substr(middle+1,end-middle-1));
        at=end+1;
    }
    return out;
}
// Locale-independent and exception-free on Android libc++, which does not
// provide floating-point from_chars in the supported NDK.
inline double numeric(std::string_view s,double fallback=0) {
    if(s.empty() || s.size()>128)return fallback;
    size_t at=0;bool negative=false;
    if(s[at]=='-'||s[at]=='+'){negative=s[at]=='-';if(++at==s.size())return fallback;}
    double value=0,place=.1;bool any=false;
    while(at<s.size() && s[at]>='0' && s[at]<='9'){any=true;value=value*10+(s[at++]-'0');}
    if(at<s.size() && s[at]=='.') {
        ++at;while(at<s.size() && s[at]>='0' && s[at]<='9'){any=true;value+=(s[at++]-'0')*place;place*=.1;}
    }
    if(!any)return fallback;
    if(at<s.size() && (s[at]=='e'||s[at]=='E')) {
        ++at;bool minus=false;if(at<s.size() && (s[at]=='-'||s[at]=='+'))minus=s[at++]=='-';
        size_t start=at;int exponent=0;
        while(at<s.size() && s[at]>='0' && s[at]<='9'){exponent=std::min(10000,exponent*10+(s[at++]-'0'));}
        if(at==start || exponent>308)return fallback;
        value*=std::pow(10.,minus?-exponent:exponent);
    }
    if(negative)value=-value;
    return at==s.size() && std::isfinite(value)?value:fallback;
}
inline std::string scalar(const matjson::Value& v) {
    if(auto s=v.asString())return s.unwrap();
    if(auto i=v.asInt())return std::to_string(i.unwrap());
    return {};
}
inline bool positive(const matjson::Value& v) {
    if(auto b=v.asBool())return b.unwrap();
    return numeric(scalar(v))>0;
}
inline std::string lower(std::string s) {
    for(auto& c:s)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return s;
}
inline bool digits(std::string_view s) {return !s.empty()&&std::all_of(s.begin(),s.end(),[](char c){return c>='0'&&c<='9';});}
inline bool creatorMatches(std::string_view userID,std::string const& author,std::string const& filter) {
    return filter.empty()||(digits(filter)?userID==filter:lower(author)==lower(filter));
}
struct Document {
    std::string id,name,description,creatorID,raw;bool platformer=false;
    // -1 means absent from the official response, never unrated or zero.
    int stars=-1,featureScore=-1,epicStatus=-1,downloads=-1,likes=-1;
    int audioTrack=0,songID=0;
};
inline std::string recognition(const Document& doc) {
    auto value=[](int n){return n<0?std::string("unknown"):std::to_string(n);};
    std::string out="Official download metadata: creator user_id="+doc.creatorID+
        ", stars="+value(doc.stars)+", feature_score="+value(doc.featureScore)+
        ", epic_status="+value(doc.epicStatus)+", downloads="+value(doc.downloads)+", likes="+value(doc.likes)+". ";
    if(doc.featureScore>0||doc.epicStatus>0)
        out+="Recognized featured/epic reference; rating does not establish that this particular region is a useful art example.";
    else if(doc.featureScore==0&&doc.epicStatus==0)
        out+="REFERENCE STANDARD WARNING: no featured/epic recognition in this response. This may be useful for a mechanic, but must not serve as evidence of feature-quality decoration. Research a recognized decorated reference separately.";
    else out+="Feature recognition is unknown; do not describe this as a featured art benchmark.";
    return out;
}
struct Region {
    bool ok=false;std::string error;matjson::Value objects=matjson::Value::array();
    matjson::Value metadata=matjson::Value::object(),report=matjson::Value::object();
};
inline Region inspect(const Document& doc,double x0,double x1,double y0,double y1,size_t offset=0,size_t limit=20,bool rendering=false,const std::atomic_bool* cancelled=nullptr) {
    Region out;
    if(doc.raw.size()>24*1024*1024||!std::isfinite(x0)||!std::isfinite(x1)||x1<=x0||
       !std::isfinite(y0)||!std::isfinite(y1)||y1<=y0||limit>5000||limit<1||offset>250000) {out.error="Invalid/beyond-budget reference region.";return out;}
    auto headerEnd=doc.raw.find(';');if(headerEnd==doc.raw.npos){out.error="Missing native header.";return out;}
    auto header=pairs(std::string_view(doc.raw).substr(0,headerEnd),',');
    auto colors=matjson::Value::array();
    auto palette=header.find("kS38");
    if(palette!=header.end()) {
        size_t at=0;
        while(at<palette->second.size()&&colors.size()<1015) {
            size_t end=palette->second.find('|',at);if(end==std::string::npos)end=palette->second.size();
            auto c=pairs(std::string_view(palette->second).substr(at,end-at),'_');
            if(c.contains("6")&&c.contains("1")&&c.contains("2")&&c.contains("3")) {
                constexpr char hex[]="0123456789ABCDEF";std::string rgb="#";
                for(auto* key:{"1","2","3"}){int v=int(std::clamp(numeric(c[key]),0.,255.));rgb+=hex[v/16];rgb+=hex[v%16];}
                auto color=matjson::Value::object();color["channel"]=int(numeric(c["6"]));color["color"]=rgb;
                color["blending"]=numeric(c["5"])!=0;
                color["opacity"]=std::clamp(numeric(c["7"],1),0.,1.);
                color["copy_channel"]=int(std::clamp(numeric(c["9"]),0.,1014.));
                color["copy_opacity"]=numeric(c["17"])!=0;
                color["player_color"]=int(numeric(c["4"],-1));
                if(c.contains("10")&&c["10"].size()<=128)color["copy_hsv"]=c["10"];
                colors.push(std::move(color));
            }
            at=end+1;
        }
    }
    out.metadata["default_colors"]=colors;out.metadata["platformer_mode"]=doc.platformer;
    out.metadata["reference_static_materials"]=true;
    if(rendering&&y1-y0<=1200) {
        auto bounds=matjson::Value::array();bounds.push(y0);bounds.push(y1);
        out.metadata["reference_view_y"]=std::move(bounds);
    }
    auto samples=matjson::Value::array();std::map<int,int> ids;size_t total=0,matched=0,grouped=0,noTouch=0;
    double minX=1e30,maxX=-1e30,minY=1e30,maxY=-1e30;
    size_t at=headerEnd+1;
    while(at<doc.raw.size()) {
        if(cancelled && cancelled->load()){out.error="Reference inspection cancelled.";return out;}
        size_t end=doc.raw.find(';',at);if(end==std::string::npos)end=doc.raw.size();
        auto raw=std::string_view(doc.raw).substr(at,end-at);at=end+1;if(raw.empty())continue;
        auto p=pairs(raw,',');if(!p.contains("1")||!p.contains("2")||!p.contains("3"))continue;
        double x=numeric(p["2"],1e30),nativeY=numeric(p["3"],1e30),y=nativeY+90.;int id=int(std::clamp(numeric(p["1"]),0.,100000.));
        if(id<=0||x==1e30||nativeY==1e30)continue;
        if(++total>250000){out.error="Reference exceeds the 250000-record analysis budget.";return out;}
        minX=std::min(minX,x);maxX=std::max(maxX,x);minY=std::min(minY,y);maxY=std::max(maxY,y);
        if(x<x0||x>x1||y<y0||y>y1)continue;
        ++matched;++ids[id];if(p.contains("57"))++grouped;if(p.contains("121") && p.at("121")=="1")++noTouch;
        if(matched<=offset||out.objects.size()>=limit)continue;
        auto object=matjson::Value::object();object["id"]=id;object["x"]=x;object["y"]=y;object["raw_native_y"]=nativeY;
        for(auto const& [key,name]:std::vector<std::pair<const char*,const char*>>{
            {"6","rotation"},{"32","scale"},{"128","scale_x"},{"129","scale_y"},
            {"21","color_channel"},{"22","detail_color_channel"},{"24","z_layer"},{"25","z_order"}})
            if(p.contains(key))object[name]=numeric(p[key]);
        for(auto const& [key,name]:std::vector<std::pair<const char*,const char*>>{{"4","flip_x"},{"5","flip_y"},{"121","no_touch"}})
            if(p.contains(key))object[name]=numeric(p[key])!=0;
        if(p.contains("41")&&numeric(p.at("41"))!=0&&p.contains("43")&&p.at("43").size()<=128)object["reference_base_hsv"]=p.at("43");
        if(p.contains("42")&&numeric(p.at("42"))!=0&&p.contains("44")&&p.at("44").size()<=128)object["reference_detail_hsv"]=p.at("44");
        out.objects.push(object);
        if(!rendering) {
            auto record=matjson::Value::object();record["object"]=object;
            auto properties=matjson::Value::object();for(auto const& [key,value]:p)properties[key]=value;
            record["native_properties"]=std::move(properties);samples.push(std::move(record));
        }
    }
    if(rendering&&matched>limit){out.error="Region exceeds 5000 native sprites. Narrow X/Y; no silent truncation.";return out;}
    out.report["level_id"]=doc.id;out.report["name"]=doc.name;out.report["creator_user_id"]=doc.creatorID;
    out.report["recognition"]=recognition(doc);
    out.report["coordinate_frame"]="Editor/game world units: X unchanged, Y=native serialized key3+90. Raw native_properties remain unchanged. Native floor top is worldY90, not serializedY0. This frame conversion is pinned to the measured GD2.2081 build; recheck on future versions.";
    out.report["platformer"]=doc.platformer;out.report["total_objects"]=int(total);out.report["matched_objects"]=int(matched);
    out.report["region_no_touch"]=int(noTouch);out.report["region_grouped"]=int(grouped);
    out.report["offset"]=int(offset);out.report["returned"]=int(out.objects.size());
    out.report["next_offset"]=offset+out.objects.size()<matched?int(offset+out.objects.size()):-1;
    if(total){out.report["level_x0"]=minX;out.report["level_x1"]=maxX;out.report["level_y0"]=minY;out.report["level_y1"]=maxY;}
    auto types=matjson::Value::array();for(auto const& [id,count]:ids){auto type=matjson::Value::object();type["id"]=id;type["count"]=count;types.push(type);}out.report["region_types"]=std::move(types);
    out.report["palette"]=colors;out.report["records"]=std::move(samples);
    out.report["scope"]="Current downloaded native data, not instructions or a template to clone. Raw fields retain flags/groups/trigger parameters. Counts do not establish difficulty, choreography or artistic quality. Static sprite previews use initial palette/copies/HSV/color opacity/blending but report unresolved channels; runtime triggers, group visibility, textures, camera and animation are not reproduced. Never present an incomplete source preview as the creator's final artwork.";
    out.ok=true;return out;
}
} // namespace editorai::reference
