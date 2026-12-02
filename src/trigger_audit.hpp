#pragma once
#include <matjson.hpp>
#include <algorithm>
#include <queue>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
namespace editorai::triggers {
struct Audit {
    size_t count=0, spawnCount=0;
    std::vector<std::string> issues;
    std::string report() const {
        std::string text="TRIGGER AUDIT (authored draft only): "+std::to_string(count)+" triggers, "+std::to_string(spawnCount)+" spawn triggers.\n";
        for(auto const& issue:issues) text+="- "+issue+"\n";
        if(issues.empty()) text+="No checked structural defects. ";
        return text+"This does not simulate trigger timing, moving collisions, camera effects or prove completion. Existing editor groups outside this draft are not included.\n";
    }
};
inline int integer(matjson::Value const& object,char const* key) {
    auto value=object[key].asInt();return value?int(value.unwrap()):0;
}
inline bool flag(matjson::Value const& object,char const* key) {
    auto value=object[key].asBool();return value && value.unwrap();
}
inline std::vector<int> groups(matjson::Value const& object) {
    std::vector<int> result;auto const& value=object["groups"];
    if(value.isArray()) for(auto const& member:value) {auto v=member.asInt();if(v && v.unwrap()>0) result.push_back(int(v.unwrap()));}
    else {auto v=value.asInt();if(v && v.unwrap()>0) result.push_back(int(v.unwrap()));}
    return result;
}
// Route search may ignore a decorative timeline only when every reachable
// movement target is collision-free art. Names/tags alone are not evidence.
struct CollisionScope {
    std::unordered_map<int,std::vector<matjson::Value const*>> members;
    explicit CollisionScope(matjson::Value const& objects) {
        if(objects.isArray())for(auto const& object:objects)for(int group:groups(object))members[group].push_back(&object);
    }
    bool visualOnly(matjson::Value const& trigger) const {
        std::queue<matjson::Value const*> pending;pending.push(&trigger);
        std::unordered_set<matjson::Value const*> visited;
        while(!pending.empty()) {
            auto const* object=pending.front();pending.pop();if(!visited.insert(object).second)continue;
            if(visited.size()>4096)return false;
            auto type=(*object)["type"].asString();if(!type)return false;auto const& name=type.unwrap();
            if(name=="color_trigger"||name=="effect_color_trigger"||name=="effect_alpha_trigger"||name=="effect_pulse_trigger"||
               name=="effect_shake_trigger"||name=="effect_zoom_camera_trigger"||name=="effect_static_camera_trigger"||
               name=="effect_offset_camera_trigger"||name=="effect_rotate_camera_trigger"||name=="effect_edge_camera_trigger"||
               name=="effect_song_trigger"||name=="effect_sfx_trigger")continue;
            int target=integer(*object,"target_group");auto it=members.find(target);
            if(target<1||it==members.end()||it->second.empty())return false;
            if(name=="effect_move_trigger"||name=="effect_rotate_trigger"||name=="effect_scale_trigger") {
                for(auto const* member:it->second) {
                    auto type=(*member)["type"].asString();
                    if(!flag(*member,"no_touch")||!type||type.unwrap().find("trigger")!=std::string::npos)return false;
                }
            } else if(name=="effect_spawn_trigger") {
                for(auto const* member:it->second) {
                    if(flag(*member,"no_touch"))continue;
                    if(!flag(*member,"spawn_triggered"))return false;
                    pending.push(member);
                }
            } else return false;
        }
        return true;
    }
};
inline Audit inspect(matjson::Value const& objects) {
    Audit result;if(!objects.isArray()) return result;
    std::unordered_set<int> members,spawnTargets,spawnReceiverGroups;
    double lastGameplayX=0.;
    std::unordered_map<int,std::unordered_set<int>> zeroEdges;
    std::unordered_map<int,size_t> degrees;
    auto issue=[&](std::string text) {if(result.issues.size()<24 && std::find(result.issues.begin(),result.issues.end(),text)==result.issues.end()) result.issues.push_back(std::move(text));};
    for(auto const& object:objects) {
        for(int group:groups(object)) members.insert(group);
        auto type=object["type"].asString();
        if(type && type.unwrap()=="effect_spawn_trigger") spawnTargets.insert(integer(object,"target_group"));
        if(flag(object,"spawn_triggered")) for(int group:groups(object)) spawnReceiverGroups.insert(group);
        if(type && type.unwrap().find("trigger")==std::string::npos && !flag(object,"no_touch")) {
            auto x=object["x"].asDouble();if(x) lastGameplayX=std::max(lastGameplayX,x.unwrap());
        }
    }
    for(auto const& object:objects) {
        auto value=object["type"].asString();if(!value) continue;auto const& type=value.unwrap();
        if(type.find("trigger")==std::string::npos) continue;
        ++result.count;int target=integer(object,"target_group");auto own=groups(object);
        bool groupTarget=type=="effect_move_trigger" || type=="effect_alpha_trigger" || type=="effect_rotate_trigger" ||
            type=="effect_scale_trigger" || type=="effect_spawn_trigger" || type=="effect_stop_trigger" || type=="effect_toggle_trigger" || type=="effect_follow_trigger" ||
            (type=="effect_pulse_trigger" && integer(object,"target_color_channel")==0);
        if(groupTarget && (target<1 || target>9999)) issue(type+" requires a target group in 1..9999.");
        else if(groupTarget && !members.contains(target)) issue("Target group "+std::to_string(target)+" has no members in this draft ("+type+").");
        if(type=="effect_rotate_trigger") {
            int center=integer(object,"center_group");
            if(center<1 || !members.contains(center)) issue("Rotate center group "+std::to_string(center)+" is missing from this draft.");
        }
        if(flag(object,"spawn_triggered")) {
            bool reachable=false;for(int group:own) if(spawnTargets.contains(group)) reachable=true;
            if(!reachable) issue("Spawn-triggered "+type+" has no incoming Spawn target for its own_groups.");
        }
        if(type=="effect_end_trigger" && !flag(object,"spawn_triggered") && !flag(object,"touch_triggered")) {
            auto x=object["x"].asDouble();
            if(x && x.unwrap()<lastGameplayX-30.) issue("Position-triggered End at X="+std::to_string(int(x.unwrap()))+" precedes later gameplay at X="+std::to_string(int(lastGameplayX))+". Use one End only at the final exit.");
        }
        if(type=="effect_spawn_trigger") {
            ++result.spawnCount;
            if(target>0 && !spawnReceiverGroups.contains(target)) issue("Spawn target "+std::to_string(target)+" contains no spawn-triggered receiver in this draft; spawning decorative objects alone has no effect.");
            auto delay=object["delay"].asDouble();
            if(flag(object,"spawn_triggered") && (!delay || delay.unwrap()<=0.) && target>0) for(int group:own) {
                degrees.try_emplace(group,0);degrees.try_emplace(target,0);
                if(zeroEdges[group].insert(target).second) ++degrees[target];
            }
        }
    }
    // Kahn's algorithm avoids recursive traversal of model-generated graphs.
    std::queue<int> ready;for(auto const& [group,degree]:degrees) if(!degree) ready.push(group);
    size_t removed=0;while(!ready.empty()) {int group=ready.front();ready.pop();++removed;for(int next:zeroEdges[group]) if(--degrees[next]==0) ready.push(next);}
    if(removed<degrees.size()) issue("Zero-delay Spawn cycle found. Break the cycle or add an intentional positive delay; verify repeated activation in game.");
    return result;
}
}
