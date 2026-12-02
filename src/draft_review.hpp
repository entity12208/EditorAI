#pragma once
#include <matjson.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <set>
#include <string>
#include <vector>
#include <utility>
#include <map>
#include "replay_input.hpp"

// Authored repetition.
namespace editorai::draft {
inline matjson::Value metadataSummary(matjson::Value const& metadata) {
    auto out=metadata.isObject()?metadata:matjson::Value::object();
    out.erase("scene_sources");out.erase("corridor_sources");out.erase("corridor_checkpoints");
    return out;
}
inline matjson::Value corridorReadback(matjson::Value const& metadata,std::string const& name) {
    auto const& source=metadata["corridor_sources"][name];
    if(!source.isObject())return matjson::Value(nullptr);
    auto out=matjson::Value::object();out["source_kind"]="flight_corridor";
    out["name"]=name;out["source"]=source;out["source_state"]=source["detached"].asBool().unwrapOr(false)?"removed for redesign; control contract retained":"applied draft source";
    out["repair_tool"]="compose_corridor";
    auto const& checkpoint=metadata["corridor_checkpoints"][name];
    out["checkpoint_available"]=checkpoint.isObject();
    if(checkpoint.isObject()) {
        out["checkpoint_revision"]=checkpoint["revision"];out["checkpoint_objects"]=int64_t(checkpoint["objects"].size());
        out["restore_tool"]="undo_draft_edit(corridor=name,revision=current,restore_inputs=true)";
    }
    out["scope"]="Editable measured-flight recipe, not an art scene or current native proof. Own its complete saved x0..x1 before replacement; retain controls and re-test after edits.";
    return out;
}
inline std::string corridorName(matjson::Value const& object) {return object["eai_corridor"].asString().unwrapOr("");}
inline bool preserveCorridor(matjson::Value const& object,std::string const& redesign) {
    auto name=corridorName(object);return !name.empty()&&name!=redesign;
}
struct CorridorChange {
    std::string error,inputs;matjson::Value metadata=nullptr,objects=nullptr;double x0=0,x1=0;
};
inline bool corridorBounds(matjson::Value const& source,double& a,double& b) {
    auto x=source["x0"].asDouble(),y=source["x1"].asDouble();
    if(!x||!y||!std::isfinite(x.unwrap())||!std::isfinite(y.unwrap())||x.unwrap()>=y.unwrap())return false;
    a=x.unwrap();b=y.unwrap();return true;
}
// One exact previous version per named source. It is a repair aid, never a
// certificate: restored geometry/controls must earn new revision-bound evidence.
inline CorridorChange checkpointCorridor(matjson::Value const& objects,matjson::Value const& metadata,
    std::string const& name,std::string const& inputs,int64_t revision,double x0,double x1,bool captureCurrent=true) {
    CorridorChange out;auto const& source=metadata["corridor_sources"][name];double a=0,b=0;
    auto fail=[&](char const* error){out.error=error;return out;};
    if(name.empty()||name.size()>64||!corridorBounds(source,a,b)||!std::isfinite(x0)||!std::isfinite(x1)||x0>a||x1<b)
        return fail("Redesign needs an existing named corridor and its complete saved x0..x1. Inspect get_scene(name); nothing changed.");
    if(source["detached"].asBool().unwrapOr(false)) {
        if(!metadata["corridor_checkpoints"][name].isObject())return fail("Detached corridor has no recovery checkpoint; recompose its named source.");
        out.metadata=metadata;return out; // never replace a useful backup with an empty source
    }
    auto saved=matjson::Value::array();
    for(auto const& object:objects)if(corridorName(object)==name) {
        auto x=object["x"].asDouble();if(!x||!std::isfinite(x.unwrap())||x.unwrap()<x0||x.unwrap()>x1||x.unwrap()<a||x.unwrap()>b)
            return fail("Redesign bounds miss objects owned by this corridor; use its complete source bounds.");
        saved.push(object);
    }
    if(saved.size()&&!captureCurrent&&metadata["corridor_checkpoints"][name].isObject()){out.metadata=metadata;return out;}
    if(!saved.size()||saved.size()>2048||inputs.size()>200000)return fail("Corridor checkpoint needs1..2048 owned objects and a bounded input proposal; nothing changed.");
    auto candidate=metadata;auto& checkpoints=candidate["corridor_checkpoints"];
    if(!checkpoints.isObject())checkpoints=matjson::Value::object();
    auto snapshot=matjson::Value::object();snapshot["source"]=source;snapshot["objects"]=saved;
    snapshot["inputs"]=inputs;snapshot["revision"]=revision;checkpoints[name]=std::move(snapshot);
    size_t count=0;for(auto const& c:checkpoints)count+=c["objects"].size();
    if(checkpoints.size()>64||count>8192||checkpoints.dump().size()>4000000)return fail("Corridor recovery storage is full; unchanged. Restore/recompose existing sources before adding more checkpoints.");
    out.metadata=std::move(candidate);return out;
}
inline bool readCorridorScore(matjson::Value const& array,std::vector<replay::TimedInput>& events) {
    if(!array.isArray()||array.size()>5000)return false;
    for(auto const& e:array) {
        auto t=e["time"].asDouble(),p=e["player"].asDouble(),b=e["button"].asDouble();auto down=e["down"].asBool();
        double player=e.contains("player")?(p?p.unwrap():-1):1,button=e.contains("button")?(b?b.unwrap():-1):1;
        if(!t||!down||!std::isfinite(player)||!std::isfinite(button)||player!=std::floor(player)||button!=std::floor(button)||player<1||player>2||button<1||button>3)return false;
        events.push_back({t.unwrap(),int(player),int(button),down.unwrap()});
    }
    return replay::validPlan(events);
}
inline CorridorChange restoreCorridor(matjson::Value const& objects,matjson::Value const& metadata,
    std::string const& name,std::string const& currentInputs,bool restoreInputs=true) {
    CorridorChange out;auto const& checkpoint=metadata["corridor_checkpoints"][name];auto const& source=checkpoint["source"];
    auto fail=[&](std::string error){out.error=std::move(error);return out;};
    if(name.empty()||name.size()>64||!checkpoint.isObject()||!corridorBounds(source,out.x0,out.x1)||
       !checkpoint["objects"].isArray()||!checkpoint["objects"].size()||checkpoint["objects"].size()>2048)
        return fail("No complete recovery checkpoint for this corridor; inspect get_scene(name).");
    double a=0,b=0;if(corridorBounds(metadata["corridor_sources"][name],a,b)){out.x0=std::min(out.x0,a);out.x1=std::max(out.x1,b);}
    auto revised=matjson::Value::array();
    for(auto const& object:objects) {
        if(corridorName(object)!=name)revised.push(object);
        else {auto x=object["x"].asDouble();if(!x||!std::isfinite(x.unwrap()))return fail("Current named corridor has an invalid center; nothing restored.");out.x0=std::min(out.x0,x.unwrap());out.x1=std::max(out.x1,x.unwrap());}
    }
    for(auto const& object:checkpoint["objects"]) {
        auto x=object["x"].asDouble();if(corridorName(object)!=name||!x||!std::isfinite(x.unwrap())||x.unwrap()<out.x0||x.unwrap()>out.x1)
            return fail("Checkpoint objects do not match their saved source; nothing restored.");
        revised.push(object);
    }
    std::string inputProposal=currentInputs;
    if(restoreInputs) {
        auto old=matjson::parse(checkpoint["inputs"].asString().unwrapOr("")),now=matjson::parse(currentInputs);
        std::vector<replay::TimedInput> before,saved,fragment,merged;std::string error;
        auto begin=source["start"].asDouble(),end=source["end"].asDouble();
        if(!old||!now||!begin||!end||!readCorridorScore(old.unwrap(),saved)||!readCorridorScore(now.unwrap(),before))
            return fail("Saved/current controls are unavailable. Use restore_inputs=false for geometry only, then author/retest compatible controls.");
        for(auto const& e:saved)if(e.time>=begin.unwrap()&&e.time<=end.unwrap()&&e.player==1&&e.button==1)fragment.push_back(e);
        for(auto const& e:before)if(e.time>=begin.unwrap()&&e.time<=end.unwrap()&&(e.player!=1||e.button!=1))fragment.push_back(e);
        if(!replay::replacePlanWindow(before,begin.unwrap(),end.unwrap(),fragment,merged,error))
            return fail("Saved controls do not join the current approach/suffix: "+error+" Use restore_inputs=false, then deliberately repair the input handoff.");
        auto array=matjson::Value::array();for(auto const& e:merged){auto v=matjson::Value::object();v["time"]=e.time;v["down"]=e.down;v["player"]=e.player;v["button"]=e.button;array.push(std::move(v));}inputProposal=array.dump();
    }
    out.metadata=metadata;out.metadata["corridor_sources"][name]=source;
    out.objects=std::move(revised);out.inputs=std::move(inputProposal);return out;
}
// Source locality for assigning repairs. These are authored centers, not
// collision bounds or a replacement for the engine's endpoint/length policy.
inline matjson::Value ownershipContext(matjson::Value const& objects,
    matjson::Value const& metadata=matjson::Value::object()) {
    struct Group {std::string kind,name;size_t count=0,scenery=0;double lo=0,hi=0,sceneryEnd=0;bool haveScenery=false;};
    std::map<std::pair<std::string,std::string>,Group> groups;size_t skipped=0;
    if(objects.isArray())for(auto const& object:objects) {
        auto x=object["x"].asDouble();
        if(!object.isObject()||!x||!std::isfinite(x.unwrap())){++skipped;continue;}
        auto scene=object["eai_scene"].asString(),corridor=object["eai_corridor"].asString();
        std::string kind="unclassified",name;
        if(scene&&!scene.unwrap().empty()){kind="scene";name=scene.unwrap();}
        else if(corridor&&!corridor.unwrap().empty()){kind="corridor";name=corridor.unwrap();}
        if(name.size()>96){++skipped;continue;}
        auto& group=groups[{kind,name}];group.kind=kind;group.name=name;
        if(!group.count)group.lo=group.hi=x.unwrap();else{group.lo=std::min(group.lo,x.unwrap());group.hi=std::max(group.hi,x.unwrap());}
        ++group.count;
        auto type=object["type"].asString();
        bool namedTrigger=type&&type.unwrap().find("trigger")!=std::string::npos;
        if(object["no_touch"].asBool().unwrapOr(false)&&!namedTrigger){
            ++group.scenery;group.sceneryEnd=group.haveScenery?std::max(group.sceneryEnd,x.unwrap()):x.unwrap();group.haveScenery=true;
        }
    }
    std::vector<Group const*> ordered;for(auto const& [_,group]:groups)ordered.push_back(&group);
    std::stable_sort(ordered.begin(),ordered.end(),[](auto a,auto b){return a->hi>b->hi;});
    auto out=matjson::Value::object(),items=matjson::Value::array();
    for(size_t i=0;i<std::min<size_t>(12,ordered.size());++i){
        auto const& g=*ordered[i];auto item=matjson::Value::object();
        item["kind"]=g.kind;item["source"]=g.name;item["objects"]=int64_t(g.count);
        item["center_x0"]=g.lo;item["center_x1"]=g.hi;item["no_touch_nontrigger_count"]=int64_t(g.scenery);
        if(g.haveScenery)item["no_touch_center_x1"]=g.sceneryEnd;
        if(g.kind=="scene") {
            item["preferred_role"]="decoration";
            auto const& source=metadata["scene_sources"][g.name];
            auto x=source["x0"].asDouble(),span=source["span"].asDouble();
            if(x&&span&&std::isfinite(x.unwrap())&&std::isfinite(span.unwrap())&&span.unwrap()>0&&std::isfinite(x.unwrap()+span.unwrap())){
                item["required_task_x0"]=x.unwrap();item["required_task_x1"]=x.unwrap()+span.unwrap();
                item["whole_source_ownership_required"]=true;
            }
        } else if(g.kind=="corridor") {
            item["preferred_role"]="gameplay";
            auto const& source=metadata["corridor_sources"][g.name];
            auto a=source["x0"].asDouble(),b=source["x1"].asDouble();
            if(a&&b&&std::isfinite(a.unwrap())&&std::isfinite(b.unwrap())&&a.unwrap()<b.unwrap()){
                item["required_task_x0"]=a.unwrap();item["required_task_x1"]=b.unwrap();
                item["whole_source_ownership_required"]=true;
            }
        }
        item["repair_via"]=g.kind=="scene"?"decoration: get_scene then patch the named source (effects can also edit it); gameplay replacements preserve decoration. Task bounds must own the COMPLETE declared scene, even for a small patch":
            g.kind=="corridor"?"gameplay: inspect/recompose the named measured corridor":"inspect actual objects before assigning an owner";
        items.push(std::move(item));
    }
    out["groups"]=std::move(items);out["groups_omitted"]=int64_t(ordered.size()>12?ordered.size()-12:0);out["invalid_objects_skipped"]=int64_t(skipped);
    auto detached=matjson::Value::array();size_t detachedCount=0;
    for(auto const& source:metadata["corridor_sources"])if(source["detached"].asBool().unwrapOr(false)) {
        ++detachedCount;if(detached.size()>=12)continue;
        auto item=matjson::Value::object();item["name"]=source.getKey().value_or("");item["required_task_x0"]=source["x0"];item["required_task_x1"]=source["x1"];
        item["repair_via"]="gameplay: recompose this named corridor, or undo_draft_edit(corridor=name,revision=current) to recover its checkpoint. Its control contract is still active.";detached.push(std::move(item));
    }
    out["detached_corridors_omitted"]=int64_t(detachedCount-detached.size());out["detached_corridors"]=std::move(detached);
    out["scope"]="Authored object centers including trigger positions, not native bounds or completion. NoTouch nontrigger is a flag/name heuristic, not collision certification. Compare the pacing endpoint to source extents before assigning repairs. A long scene tail needs its scene source owner; gameplay replacement preserves it. Named source edits replace the old source: assign required_task_x0..required_task_x1, not just the tail. If absent, inspect the source bounds first.";
    return out;
}

// Exact authored-object comparison only. Do not collapse pasted text, spatially
// similar objects, array order, different transforms/materials, or edit commands.
inline std::string authoredKey(matjson::Value const& value) {
    if(value.isObject()) {
        std::vector<std::pair<std::string,std::string>> fields;
        for(auto const& field:value)if(auto key=field.getKey())fields.emplace_back(*key,authoredKey(field));
        std::sort(fields.begin(),fields.end());std::string out="{";
        for(auto const& [key,text]:fields){if(out.size()>1)out+=',';out+=matjson::Value(key).dump()+":"+text;}
        return out+"}";
    }
    if(value.isArray()) {
        std::string out="[";for(auto const& item:value){if(out.size()>1)out+=',';out+=authoredKey(item);}return out+"]";
    }
    if(value.isExactlyDouble()) {
        double number=value.asDouble().unwrapOr(0);
        if(std::isfinite(number)&&std::trunc(number)==number&&std::abs(number)<=9007199254740991.)
            return matjson::Value(int64_t(number)).dump();
    }
    return value.dump();
}
inline size_t repeatedEntries(matjson::Value const& existing,matjson::Value const& incoming) {
    if(!existing.isArray()||!incoming.isArray()||!existing.size()||!incoming.size())return 0;
    std::multiset<std::string> remaining;
    for(auto const& object:incoming) {
        if(!object.isObject()||object.contains("op"))return 0;
        remaining.insert(authoredKey(object));
    }
    size_t found=0;
    for(auto const& object:existing) {
        auto it=remaining.find(authoredKey(object));
        if(it!=remaining.end()){remaining.erase(it);++found;if(remaining.empty())break;}
    }
    return found;
}
}

// Draft readiness.
namespace editorai::readiness {
// Detect genuinely empty scenery stretches, not an object-count art score.
// Short pauses remain allowed; a continuous large silhouette counts as scenery.
inline std::vector<std::pair<double,double>> sceneryGaps(matjson::Value const& objects,double end,double minimum=900) {
    std::vector<std::pair<double,double>> spans,gaps;
    if(!objects.isArray()||!std::isfinite(end)||end<=0||!std::isfinite(minimum)||minimum<=0)return gaps;
    for(auto const& o:objects) {
        auto type=o["type"].asString();auto touch=o["no_touch"].asBool();
        auto native=o["eai_native_part"].asBool();
        bool nativeMaterial=native&&native.unwrap()&&o["id"].isNumber();
        if(!touch||!touch.unwrap()||(!type&&!nativeMaterial)||(type&&type.unwrap().find("trigger")!=std::string::npos))continue;
        auto x=o["x"].asDouble();if(!x||!std::isfinite(x.unwrap()))continue;
        auto scale=o["scale"].asDouble(),sx=o["scale_x"].asDouble();
        auto sy=o["scale_y"].asDouble(),rotation=o["rotation"].asDouble();
        double angle=(rotation?rotation.unwrap():0)*3.141592653589793/180.;
        double half=15*(std::abs(std::cos(angle))*(sx?sx.unwrap():scale?scale.unwrap():1)+
            std::abs(std::sin(angle))*(sy?sy.unwrap():scale?scale.unwrap():1));
        // Native and fine-strip dimensions already include resolved scaling.
        // They are world bounds, not a nominal30u tile scaled a second time.
        auto w=o["eai_native_w"].asDouble(),h=o["eai_native_h"].asDouble();
        if(w&&h&&std::isfinite(w.unwrap())&&std::isfinite(h.unwrap())&&w.unwrap()>0&&h.unwrap()>0)
            half=(std::abs(std::cos(angle))*w.unwrap()+std::abs(std::sin(angle))*h.unwrap())/2;
        if(!std::isfinite(half)||half<=0)continue;
        half=std::min(half,300.);
        double a=std::clamp(x.unwrap()-half,0.,end),b=std::clamp(x.unwrap()+half,0.,end);
        if(b>a)spans.emplace_back(a,b);
    }
    std::sort(spans.begin(),spans.end());double covered=0;
    for(auto const& [a,b]:spans) {
        if(a-covered>=minimum)gaps.emplace_back(covered,a);
        covered=std::max(covered,b);
    }
    if(end-covered>=minimum)gaps.emplace_back(covered,end);
    return gaps;
}
inline std::string gapReport(std::vector<std::pair<double,double>> const& gaps) {
    if(gaps.empty())return {};
    std::string out="Long stretches have no authored NoTouch scenery: ";
    size_t shown=0;
    for(auto const& [a,b]:gaps) {
        if(shown++)out+=", ";
        out+="X="+std::to_string(int(a))+".."+std::to_string(int(b));
        if(shown==12)break;
    }
    return out+". Develop these missing visual sections, keeping short breathing spaces and readable hazards. This checks coverage only; it does not grade artistic quality.\n";
}
}
