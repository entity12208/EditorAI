#pragma once
#include <matjson.hpp>
#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace editorai::readback {
// Values come from the live GameObject, never inferred from its catalog name.
struct Object {
    int id=0,baseColor=-1,detailColor=-1,zLayer=0,zOrder=0,editorLayer=0,editorLayer2=0;
    std::string type="unknown";
    double x=0,y=0,rotation=0,scaleX=1,scaleY=1;
    bool flipX=false,flipY=false,noTouch=false,passable=false,hide=false,highDetail=false;
    bool noGlow=false,dontFade=false,dontEnter=false,noEffects=false;
    bool solid=false,hazard=false,decoration=false;
    std::vector<int> groups;
};
inline matjson::Value describe(Object const& o,std::map<std::string,std::string> const* native=nullptr,bool compact=false) {
    auto value=matjson::Value::object();
    value["id"]=o.id;value["type"]=o.type;value["x"]=o.x;value["y"]=o.y;
    // Native GameObject custom scales use zero for the unset/default 1x
    // value. Keep raw serialized fields separate from these effective scales.
    value["rotation"]=o.rotation;value["scale_x"]=o.scaleX==0?1:o.scaleX;value["scale_y"]=o.scaleY==0?1:o.scaleY;
    value["flip_x"]=o.flipX;value["flip_y"]=o.flipY;
    value["no_touch"]=o.noTouch;value["passable"]=o.passable;value["hide"]=o.hide;
    value["high_detail"]=o.highDetail;value["no_glow"]=o.noGlow;
    value["dont_fade"]=o.dontFade;value["dont_enter"]=o.dontEnter;value["no_effects"]=o.noEffects;
    value["z_layer"]=o.zLayer;value["z_order"]=o.zOrder;
    value["editor_layer"]=o.editorLayer;value["editor_layer_2"]=o.editorLayer2;
    if(o.baseColor>=0)value["color_channel"]=o.baseColor;
    if(o.detailColor>=0)value["detail_color_channel"]=o.detailColor;
    auto groups=matjson::Value::array();for(int group:o.groups)groups.push(group);value["groups"]=std::move(groups);
    // NoTouch can itself make the native type Decoration. Its body remains
    // non-colliding regardless of the original solid/hazard classification.
    value["native_collision_role"]=o.noTouch?"non-colliding NoTouch body; cannot kill or support the player":
        o.solid?(o.passable?"one-way landing surface":"solid landing surface"):
        o.hazard?"physical hazard":
        o.decoration?"decoration; no landing surface":"native interaction/effect; inspect properties and replay";
    if(native) {
        auto fields=matjson::Value::object();for(auto const& [key,text]:*native)fields[key]=text;
        value["native_properties"]=std::move(fields);
    }
    if(compact) {
        for(auto key:{"flip_x","flip_y","no_touch","passable","hide","high_detail","no_glow","dont_fade","dont_enter","no_effects"})
            if(!value[key].asBool().unwrapOr(false))value.erase(key);
        for(auto key:{"rotation","z_layer","z_order","editor_layer","editor_layer_2"})
            if(value[key].asDouble().unwrapOr(0)==0)value.erase(key);
        for(auto key:{"scale_x","scale_y"})if(value[key].asDouble().unwrapOr(1)==1)value.erase(key);
        if(o.groups.empty())value.erase("groups");
    }
    return value;
}
struct Page {
    size_t offset=0,limit=80,matched=0;matjson::Value objects=matjson::Value::array();
    bool selectNext(){auto index=matched++;return index>=offset&&objects.size()<limit;}
    matjson::Value finish(double x0,double x1) const {
        auto value=matjson::Value::object();value["source"]="live editor readback; not pending draft or playtest verification";
        value["coordinate_frame"]="Current editor object world positions, with no Y shift; effective custom scales and actual native flags. Optional native_properties retain raw serialized fields (key3 uses native serialized Y). NoTouch bodies cannot count as gameplay challenges; Passable is one-way, not collision-free decoration. Preview editor layers may be dedicated staging layers rather than authored layer intent.";
        auto range=matjson::Value::array();range.push(x0);range.push(x1);value["x_range"]=std::move(range);
        value["region_object_count"]=matched;value["offset"]=offset;value["shown"]=objects.size();
        value["has_more"]=offset<matched&&objects.size()<matched-offset;
        value["next_offset"]=offset+objects.size();value["objects"]=objects;return value;
    }
};
}
