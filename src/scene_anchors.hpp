#pragma once
// Shared named construction joints let a small model connect geometry and
// revise one location without copying coordinates into every beam/curve.
#include <matjson.hpp>
#include <cmath>
#include <cctype>
#include <map>
#include <string>

namespace editorai::scene::anchors {
inline bool expand(matjson::Value const& input,matjson::Value& output,std::string& error) {
    error.clear();
    auto fail=[&](std::string message){error=std::move(message);return false;};
    if(!input.isObject()||!input["nodes"].isArray())return fail("Anchor expansion needs a scene with nodes.");
    auto span=input["span"].asDouble();
    if(!span||!std::isfinite(span.unwrap())||span.unwrap()<300||span.unwrap()>3000)return fail("Anchor scene span must be300..3000.");
    auto candidate=input;std::map<std::string,matjson::Value> joints;
    auto validPoint=[&](matjson::Value const& point,bool offset) {
        if(!point.isArray()||point.size()!=2)return false;
        auto x=point[0].asDouble(),y=point[1].asDouble();
        if(!x||!y||!std::isfinite(x.unwrap())||!std::isfinite(y.unwrap()))return false;
        return offset?std::abs(x.unwrap())<=300&&std::abs(y.unwrap())<=300:
            x.unwrap()>=0&&x.unwrap()<=span.unwrap()&&y.unwrap()>=0&&y.unwrap()<=600;
    };
    if(input.contains("anchors")) {
        auto const& anchors=input["anchors"];
        if(!anchors.isObject()||anchors.size()>128)return fail("anchors must be an object of at most128 named local [x,y] joints.");
        for(auto const& point:anchors) {
            auto key=point.getKey();if(!key||key->empty()||key->size()>64)return fail("Anchor names require1..64 letters/digits/underscore/hyphen.");
            for(unsigned char c:*key)if(!std::isalnum(c)&&c!='_'&&c!='-')return fail("Invalid anchor name: "+*key);
            if(!validPoint(point,false))return fail("Anchor '"+*key+"' needs finite local X=0..span,Y=0..600.");
            joints[*key]=point;
        }
    }
    for(size_t i=0;i<candidate["nodes"].size();++i) {
        auto& node=candidate["nodes"][i];std::string label="Node "+std::to_string(i)+": ";
        if(!node.isObject())return fail(label+"expected an object.");
        if(node["points"].isArray())for(size_t j=0;j<node["points"].size();++j) {
            auto& point=node["points"][j];auto name=point.asString();if(!name)continue;
            auto joint=joints.find(name.unwrap());if(joint==joints.end())return fail(label+"points["+std::to_string(j)+"] has unknown anchor '"+name.unwrap()+"'.");
            point=joint->second;
        }
        if(node.contains("anchor_offset")&&!node.contains("at_anchor"))return fail(label+"anchor_offset requires at_anchor.");
        if(node.contains("at_anchor")) {
            auto name=node["at_anchor"].asString();
            if(!name||!joints.contains(name.unwrap()))return fail(label+"at_anchor needs a defined anchor name.");
            if(node.contains("x")||node.contains("y")||node.contains("attach_to"))return fail(label+"at_anchor replaces explicit x/y; do not combine it with attach_to.");
            auto point=joints[name.unwrap()];double dx=0,dy=0;
            if(node.contains("anchor_offset")) {
                if(!validPoint(node["anchor_offset"],true))return fail(label+"anchor_offset needs finite [dx,dy] within +/-300u.");
                dx=node["anchor_offset"][0].asDouble().unwrapOr(0.);dy=node["anchor_offset"][1].asDouble().unwrapOr(0.);
            }
            node["x"]=point[0].asDouble().unwrapOr(0.)+dx;node["y"]=point[1].asDouble().unwrapOr(0.)+dy;
            node.erase("at_anchor");node.erase("anchor_offset");
        }
    }
    output=std::move(candidate);return true;
}
}
