#pragma once
#include <matjson.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace editorai::pathreview {
// Advisory, rounded centerlines kept separately from the full-precision native
// export and completion evidence. They must never become a collision solver.
inline double rounded(double value,double scale){return std::round(value*scale)/scale;}
inline bool point(matjson::Value const& row) {
    if(!row.isArray()||row.size()!=6)return false;
    for(auto const& value:row)if(!value.asDouble()||!std::isfinite(value.asDouble().unwrap()))return false;
    double t=row[0].asDouble().unwrap(),mode=row[3].asDouble().unwrap(),player=row[4].asDouble().unwrap();
    return t>=0&&t<=180.1&&std::abs(row[1].asDouble().unwrap())<=1e7&&std::abs(row[2].asDouble().unwrap())<=1e7&&
        mode>=0&&mode<=7&&mode==std::floor(mode)&&player>=1&&player<=2&&player==std::floor(player)&&row[5].asDouble().unwrap()>0&&row[5].asDouble().unwrap()<=8;
}
template<class Samples>
matjson::Value capture(Samples const& samples,std::string const& name,int64_t revision,std::string const& score,
                       bool intended,bool died,double begin=0,double end=180) {
    auto result=matjson::Value::object();auto points=matjson::Value::array();
    std::vector<size_t> selected;
    for(size_t i=0;i<samples.size();++i) {
        auto const& p=samples[i];
        if(std::isfinite(p.t)&&std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.size)&&p.t>=begin&&p.t<=end&&
           p.t>=0&&p.t<=180.1&&std::abs(p.x)<=1e7&&std::abs(p.y)<=1e7&&p.mode>=0&&p.mode<=7&&p.player>=1&&p.player<=2&&p.size>0&&p.size<=8)selected.push_back(i);
    }
    size_t count=std::min<size_t>(selected.size(),intended?2048:128);
    for(size_t i=0;i<count;++i) {
        auto const& p=samples[selected[count==1?0:i*(selected.size()-1)/(count-1)]];
        auto row=matjson::Value::array();row.push(rounded(p.t,10000));row.push(rounded(p.x,100));row.push(rounded(p.y,100));
        row.push(p.mode);row.push(p.player);row.push(rounded(p.size,10000));points.push(std::move(row));
    }
    result["name"]=name;result["revision"]=revision;result["score"]=score;result["intended"]=intended;result["died"]=died;
    result["points"]=std::move(points);return result;
}
inline bool valid(matjson::Value const& record) {
    if(!record.isObject()||!record["name"].isString()||record["name"].asString().unwrap().size()>64||
       !record["score"].isString()||record["score"].asString().unwrap().size()>64||!record["revision"].asInt()||
       !record["intended"].isBool()||!record["died"].isBool()||!record["points"].isArray())return false;
    bool intended=record["intended"].asBool().unwrap();auto const& points=record["points"];
    if(points.size()<2||points.size()>(intended?2048:128)||(intended&&record["died"].asBool().unwrap()))return false;
    double previous=-1;for(auto const& row:points){if(!point(row)||row[0].asDouble().unwrap()<previous)return false;previous=row[0].asDouble().unwrap();}
    return true;
}
inline bool validStore(matjson::Value const& records) {
    if(!records.isArray()||records.size()>9||records.dump().size()>480000)return false;
    for(auto const& record:records)if(!valid(record))return false;return true;
}
inline bool retain(matjson::Value& records,matjson::Value const& record) {
    if(!valid(record))return false;
    auto recent=matjson::Value::array();bool intended=record["intended"].asBool().unwrap();
    matjson::Value baseline=nullptr;size_t diagnosticCount=0;
    if(records.isArray())for(auto const& old:records) {
        if(!valid(old)||old["revision"]!=record["revision"]||old["score"]!=record["score"])continue;
        if(old["intended"].asBool().unwrap()) {
            if(!intended||old["points"][old["points"].size()-1][0].asDouble().unwrap()>record["points"][record["points"].size()-1][0].asDouble().unwrap())baseline=old;
        } else if(intended||old["name"]!=record["name"]){recent.push(old);++diagnosticCount;}
    }
    if(intended&&baseline.isNull())baseline=record;
    if(!intended){recent.push(record);++diagnosticCount;}
    auto bounded=matjson::Value::array();if(!baseline.isNull())bounded.push(std::move(baseline));
    size_t first=diagnosticCount>8?diagnosticCount-8:0;for(size_t i=first;i<recent.size();++i)bounded.push(recent[i]);
    if(!validStore(bounded))return false;records=std::move(bounded);return true;
}
inline matjson::Value compare(matjson::Value const& records,int64_t revision,std::string const& score,
                              std::string const& name,double begin,double end) {
    auto out=matjson::Value::object();
    auto fail=[&](std::string text){out["error"]=std::move(text);return out;};
    if(!std::isfinite(begin)||!std::isfinite(end)||begin<0||end>180||end<=begin)return fail("Use finite time_start/time_end in0..180 with end>start.");
    matjson::Value const* baseline=nullptr;matjson::Value const* diagnostic=nullptr;
    if(records.isArray())for(auto const& record:records)if(valid(record)&&record["revision"].asInt().unwrap()==revision&&record["score"].asString().unwrap()==score) {
        if(record["intended"].asBool().unwrap())baseline=&record;
        else if(record["name"].asString().unwrap()==name)diagnostic=&record;
    }
    if(!diagnostic)return fail("No retained named diagnostic path for this revision and intended score. Run that named native experiment first; paths keep the latest8 diagnostics only.");
    if(!baseline)return fail("No successful intended native path for this revision and score. Replay inputs=last first. The diagnostic remains retained for comparison.");
    auto const& good=(*baseline)["points"];auto const& wrong=(*diagnostic)["points"];
    double firstTime=good[0][0].asDouble().unwrap(),lastTime=good[good.size()-1][0].asDouble().unwrap();
    if(firstTime>begin+.025||lastTime<std::min(end,wrong[wrong.size()-1][0].asDouble().unwrap())-.025)
        return fail("The successful intended native interval does not cover this diagnostic window. Replay the intended score through time_end first.");
    auto bounded=[&](matjson::Value const& points) {
        std::vector<size_t> indices;for(size_t i=0;i<points.size();++i){double t=points[i][0].asDouble().unwrap();if(t>=begin&&t<=end)indices.push_back(i);}
        auto rows=matjson::Value::array();size_t count=std::min<size_t>(64,indices.size());
        for(size_t i=0;i<count;++i)rows.push(points[indices[count==1?0:i*(indices.size()-1)/(count-1)]]);return rows;
    };
    struct Difference{size_t wrong,good;double distance;};std::vector<Difference> differences;
    for(size_t i=0;i<wrong.size();++i) {
        auto const& p=wrong[i];double t=p[0].asDouble().unwrap();if(t<begin||t>end)continue;
        double nearest=std::numeric_limits<double>::infinity();size_t index=0;
        for(size_t j=0;j<good.size();++j) {
            auto const& q=good[j];if(p[4]!=q[4])continue; // never compare P1 to P2
            double distance=std::hypot(p[1].asDouble().unwrap()-q[1].asDouble().unwrap(),p[2].asDouble().unwrap()-q[2].asDouble().unwrap());
            if(distance<nearest){nearest=distance;index=j;}
        }
        if(std::isfinite(nearest))differences.push_back({i,index,nearest});
    }
    if(differences.empty())return fail("No compatible player samples in the requested measured window. A death before this window does not test it.");
    std::stable_sort(differences.begin(),differences.end(),[](auto const& a,auto const& b){return a.distance>b.distance;});
    auto witnesses=matjson::Value::array();std::vector<double> chosen;
    for(auto const& difference:differences) {
        double time=wrong[difference.wrong][0].asDouble().unwrap();
        if(std::any_of(chosen.begin(),chosen.end(),[&](double prior){return std::abs(time-prior)<.15;}))continue;
        auto witness=matjson::Value::object();witness["diagnostic"]=wrong[difference.wrong];witness["nearest_intended_sample"]=good[difference.good];
        witness["sampled_center_separation"]=rounded(difference.distance,100);witnesses.push(std::move(witness));chosen.push_back(time);if(chosen.size()==8)break;
    }
    out["revision"]=revision;out["score"]=score;out["diagnostic"]=name;out["diagnostic_died"]=(*diagnostic)["died"];
    out["columns"]="[command_seconds, world_x, world_y, mode, player, size]";
    out["scope"]="Measured pre-command centerline samples, rounded to0.0001s/0.01u; full precision remains in native export. Compare actual route positions before a repair. Largest separations are observations, NOT safe hazard placements or timing tolerance: sampled distance is an upper bound to the continuous path distance, and hitboxes, sizes, swept motion, triggers and recovery still need native testing. Valid alternate routes need not die. No completion/difficulty/art certificate.";
    out["intended_path"]=bounded(good);out["diagnostic_path"]=bounded(wrong);out["separated_samples"]=std::move(witnesses);return out;
}
}
