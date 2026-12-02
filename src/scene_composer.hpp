#pragma once
#include <matjson.hpp>
#include "scene_assets.hpp"
#include "scene_anchors.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include <optional>

// Scene composer.
// A bounded, declarative authoring frontend. No model-authored code executes.
// Compilation is pure and atomic; the caller owns revision checks and undo.
namespace editorai::scene {
inline constexpr std::string_view GUIDE = R"scene(
SCENE COMPOSER: use compose_scene rather than bookkeeping hundreds of raw objects.
Call get_scene without a name for the scene index and current revision. Each scene
has an editable JSON source, local X coordinates, named groups and a timed cue list.
compose_scene replaces only objects owned by that scene; gameplay and neighbors
survive. Use get_scene(name) to retrieve/edit its source, then recompose and render.
Small repairs use spec={"patch_of":"relay","node_edits":[{"index":3,
"set":{"x":600}}]}. Indices are ZERO-BASED. Failed proposals are retained for
patching too, without applying any invalid objects. get_scene identifies whether
its source is an unapplied proposal. Root set:{x0,span,palette,cues,raster_step,anchors} replaces those
fields. append_nodes:[...] adds shapes; remove_nodes:[indices] deletes them after
edits. Set name to a NEW name when deriving a variation from an existing scene;
set:{x0:1200} moves the entire scene without recalculating every local coordinate.
To improve an existing scene, keep its name or patch_of without a new name.
A new name creates additional scenery; it does not rename or replace the old
scene. Near-identical overlapping scene extents are rejected to prevent stacked
"refined" copies. Add layers with append_nodes in the original scene instead.
For live classic level requests >=12 seconds, the FIRST applied scene requires
a successful full-layout native interval and fulfilled declared interactions.
An unapplied proposal stays editable while gameplay is repaired. Subsequent art
iterations still require final native/visual review; this gate is not an art score.
One scene spans 300..3000u. First design a 900..1500u hero scene, inspect it, then
develop variations. This is a drawing language, not an automatic decoration preset.
Think like an art director: recognizable silhouette, large connected masses, focal
contrast, distant forms, mechanical/material details, then restrained motion.

compose_scene(revision, spec) takes spec as a JSON STRING with this structure:
{"name":"relay","x0":0,"span":1200,"raster_step":1,"nodes":[
 {"shape":"polygon","group":"ridge","color":"distant","points":[[0,110],[160,260],[330,150],[520,290],[800,110]]},
 {"shape":"beam","group":"support","color":"body","points":[[480,110],[560,230]],"width":24},
 {"shape":"arc","group":"dish","color":"edge","x":560,"y":230,"radius":58,"start":190,"sweep":160,"width":5},
 {"shape":"rect","group":"base","color":"body","x":560,"y":114,"w":150,"h":36},
 {"shape":"disc","group":"lamp","color":"accent","x":560,"y":230,"radius":8}],
 "cues":[{"at":0,"kind":"alpha","target":"lamp","value":0},
 {"at":0.8,"kind":"alpha","target":"lamp","value":1,"duration":0.4},
 {"at":1,"kind":"rotate","target":"dish","pivot":[560,230],"degrees":18,"duration":1.2},
 {"at":1.2,"kind":"pulse","target":"lamp","hex":"FFFFFF","hold":0.1,"fade_out":0.4}]}

All coordinates are LOCAL X (0..span), absolute world Y, native floor TOP=90.
CONNECTED CONSTRUCTION: optional root anchors:{"foot1":[80,90],"eave1":[150,240],
"eave2":[430,265]} defines at most128 shared named local points. In any beam/path/
curve/polygon points array, use names as well as [x,y]: points:["foot1","eave1"].
Start the roof curve at the SAME "eave1" name; it then meets that post exactly.
Patch set:{anchors:{...}} with the complete updated map to move all connected
geometry together. Unknown/invalid joints reject atomically, never float silently.
A positioned node can use at_anchor:"foot1", optional anchor_offset:[dx,dy] (each
+/-300), instead of x/y. Existing shape conventions still apply: rect/object center,
plant/window/arch/lantern/rock/extrude bottom center. For hanging lamps use an
anchor at their bottom or existing attach_to/self_attach:"top"; at_anchor does
not invent a support or change a kit's origin. Do not combine with x/y/attach_to.
Give distinct structural joints distinct names, put grounded roots on90 or a
visible raised base, and animate coherent assemblies so their joints stay joined.

Shapes are NoTouch scenery; they do NOT create gameplay. Use ordinary EAS/region
replacement for the collision skeleton, portals and hazards. No geometry shifting.
EDITABLE PART KITS (original construction, not a complete level/style preset):
plant(x,y,w,h,species:broadleaf/fern/reed,leaf_pairs:3..12,seed) makes connected
tapered stems, irregular attached leaves, veins and coherent light/shadow planes.
arch(x,y,w,h,width) connects two grounded posts with a curved roof and joints.
window(x,y,w,h,panes:1..6) makes divided glass with restrained reflections.
lantern(x,y,w,h) connects a hanging cord to its cased light; rock(x,y,w,h,seed)
makes an irregular faceted mass. For all five, x is CENTER, y is BOTTOM; choose
color/role, named group and layer. These are NoTouch material/structure parts;
compose an original place around the route, vary proportions/seed and use plain
primitives/native sprites for bespoke features. Do not tile one kit uniformly.
To connect a kit to an earlier named asset/rect/panel, omit x/y and use
attach_to:"house",attach:"top",self_attach:"top",dx:0,dy:0. Anchor choices:
top/bottom/left/right/center. Lantern self_attach defaults to top; other kits
bottom. E.g. a lantern attached top-to-top hangs directly from an arch roof;
a plant bottom-to-top grows from a planter. Parent must precede child; unique
part groups make anchors clear. Bounds are authored assembly bounds, not physics.
Asset nodes stay one editable source index; get_scene lists their compiled parts.
extrude(x,y,w,h,depth_x?,depth_y?,contour?): a shaded solid volume. Default front
is a rectangle; optional simple (including concave) contour has 3..16 normalized [x,y] points with
X=-0.5..0.5,Y=0..1, no repeated closing point. x/y locate the front's bottom center.
depth_x/y project its back by 0 or +/-3..60u (default12,10; not both0). Side planes
receive consistent upper-left material shading; front stays its chosen color.
Use bespoke contours/proportions for connected terrain, supports, housings and
machinery, then add purposeful native details. It is not a complete architecture
or a perspective camera. Adjacent parts need matching projection and connections.
No runtime depth/lighting or collision is simulated; everything is NoTouch scenery.
No repeat on assets: author each instance so its location/scale has intent.
Plant w/h<=300; general asset w=18..900,h=24..360. Extrude volumes accept w/h from12 for shallow plinths/planters. Keep visible work inside camera.
Nodes: rect(x,y,w,h); beam or path(points,width; path may have closed:true);
curve(points:FOUR cubic Bezier controls,width,end_width): bounded smooth/tapered
strokes for model-authored branches, vines, cables and curved supports. Choose the
control points and how they connect; a curve is not a complete plant or machine.
object(id,x,y,w,h,size_mode?,rotation?,flip_x?,flip_y?,detail_color?): a native Decoration or Solid sprite, forcibly NoTouch in art. Native hazards, portals, orbs/pads and effects are rejected; default Solid objects outside the art compiler still collide.
Prefer size_mode:"bounds": w/h are measured unrotated sprite-frame dimensions in
world units, resolved against this game's native part, not a fictitious 30u tile.
Default "nominal" preserves older sources' w/30,h/30 scaling. Discover IDs with
search_objects; inspect the real appearance. Bounds include texture transparency
and may exclude child effects; they are not alpha silhouettes or collision meshes.
Measured scaling must fit native .1..10 per axis; invalid sizes reject atomically.
NoTouch, groups and palette are automatic. Portals/orbs/pads/triggers/hazards are
rejected here: author gameplay separately. Use real material/detail sprites where
flat primitives alone cannot express the subject; never scatter random catalog art.
Base/detail default to the same material. Optional detail_color is a palette role
or #RRGGBB for intentional two-material native parts, not an inherited white flash.
polygon(points, filled); optional scene raster_step:1..3 controls polygon fill
band height (default3 for existing sources). Prefer1 for foreground silhouettes,
leaves and curved architecture: measured native15x1u inert strips replace coarse
30u blocks. Smaller steps cost more objects; the8192 cap still rejects atomically.
Keep3 for distant broad forms, or split a scene if fine contours exceed the cap.
This is geometric sampling, not antialiasing, lighting or a quality certificate.
arc(x,y,radius,start,sweep,width); disc(x,y,radius<=135).
Use panel(x,y,w,h,color) for a connected material face: it generates a solid
body, directional bevel, recessed face and four subtle fasteners as ONE editable
node/group. This saves token bookkeeping; it does not design the whole scene.
Panel w/h>=12; bevel/inset must leave a valid native face. Optional bevel:3..18, inset:3..60, bolts:false,
divisions:1..8; optional edge_color, shadow_color, inset_color accept roles or
#RRGGBB. Defaults derive restrained shades from its color, not neon outlines.
Combine panels with bespoke silhouettes, braces and machinery; do not use a row
of identical panels as a substitute for original architecture.
rect x/y is its CENTER. Optional anchor:"bottom_left" or "top_left" instead
interprets x/y as that corner. A centered rect x250,w720 extends to X=-110;
use x360 or bottom_left x0 to make its left edge zero.
Angles are mathematical degrees (0 right, 90 up). width>=3. Polygons may be concave,
not self-intersecting. Up to 128 points/node, 128 nodes, 8192 emitted objects/scene.
Optional layer: distant/back/structure/front, order:-50..50; default structure.
Within a layer, higher order draws in front; equal orders follow authored node
order (later nodes in front). Each part's internal shading stays behind the next
part. Put glass behind frames/foliage and place foreground masks deliberately.
Optional repeat:{count:1..16,dx,dy}. Repeated nodes share their named group.
Palette roles: background,ground,body,shadow,edge,accent,distant,hazard. Optional
palette:{"body":"204462","edge":"64D9E8",...} sets GLOBAL role colors, not just
this scene. Omit palette after establishing one shared style. Scenery cannot use
the reserved hazard role (channel11); author hazards with color=11. Set global
metadata with ordinary META name=... desc=... bg=...; the composer preserves it.
Default role channels: body2 shadow3 edge10 accent12 distant13 hazard11,
background1000 ground1001. All default colors are initialized on the first scene.
For material shading, node color may also be "#RRGGBB" instead of a role. Use
subtle distinct fills for inset faces, bevels, glass and shadow planes, rather
than painting every face the same body color. The compiler allocates/reuses
private color channels automatically; no manual COLOR bookkeeping is needed.
Up to 32 distinct literal colors per scene. Reuse exact hex values across scenes
for cohesion. These fills stay separate from global role colors; do not manually
reuse their private channels or imitate the reserved hazard color with scenery.

Cues: at is SECONDS after player crosses x0 at normal 1x speed. Compiler builds
the Spawn receivers and private group numbers; never manually assign own_groups.
Supported kinds: move(target,dx,dy,duration,easing), rotate(target,pivot,degrees,
duration,easing), alpha(target,value,duration), pulse(target,hex,fade_in,hold,
fade_out). Target is a node group NAME within this scene. Move/rotate only affect
NoTouch art; cues do not prove gameplay, music sync or runtime camera behavior.
Easing accepts native INTEGER0..18 or names: linear, easeInOut, easeIn, easeOut,
elasticInOut/In/Out, bounceInOut/In/Out, exponentialInOut/In/Out,
sineInOut/In/Out, backInOut/In/Out. Underscores/case are ignored in names.
Each cue starts independently; movement deltas accumulate. Use explicit return
cues for oscillation. Keep dynamic art away from the readable path. Timed motion
may exceed the static bounds: inspect in native gameplay before approving it.

Do not build a row of isolated rectangles. Use polygon silhouettes and connected
beams/paths to draw recognizable architecture, sculpture, terrain or machinery.
Build a distinct foreground/middle/distant composition with controlled values.
The grounded camera is roughly Y=0..320: keep intended visible shapes within it.
Render at 500..1000u width to inspect a focal scene and a wider view for transitions.
INSPECTION: get_scene(name) also returns compiled part/layer bounds, material channels
and node indices. render_level(scene="relay",part="window",layer="structure",
x0=0,x1=900) isolates those current-draft sprites; omit part/layer for the full scene.
Render the full composition again after isolated repairs. Bounds above Y=320 may be
outside a grounded camera; this is a framing hint, not an artistic defect score.
No scene tool or object count awards a rating. Finish with current-revision views,
real gameplay checks, and an explicit list of remaining limitations.
NATIVE REVIEW: run_native_replay(duration,inputs) executes timed inputs in the
actual staged game, returning observed movement/death and native gameplay frames.
Prefer inputs="auto" for supported static normal cube gameplay: one call searches
the requested interval and executes its proposed inputs in the native editor.
An empty [] is NO INPUT, not an automatic player. Moving hazards later does not
repair a no-input collision. Other modes/orbs/pads need explicit schedules.
For supported cube gameplay, call find_route starting X=0, then pass inputs="route"
to test that exact predicted schedule without transcription. A press HOLDS until
a release; repeated down:true is not a series of taps and is rejected.
Premium live builds with an opening hero scene require an observed native interval
through that scene before extending beyond it. This is a traversal gate, not an
art rating: inspect and repair the actual frames before developing variations.
Final authoring review also requires a matching native interval through the full
draft, no checked trigger wiring defects, and no long missing scenery stretches.
Task checkmarks do not replace these checks or certify the artwork.
Unlike playtest_level's approximation, it sees real trigger motion and camera
framing. Example inputs string: [{"time":0.75,"down":true},{"time":0.83,"down":false}].
Use find_route where supported to propose inputs; a failed schedule requires
measured trace review, not automatically deleting obstacles. Starts at level
beginning; test short intervals first, then extend to the whole intended span.
Only an empty/new live-staged target can be tested during generation. A busy
placement result means wait through useful inspection, then retry. Cancel stops
replay as well as model requests. Inspect the attached frames for clipping,
visibility, pacing and motion; native frames include editor controls. Standalone clears need separate
evidence. State remaining limits rather than declaring unseen scenes perfect.
)scene";

struct Point { double x=0,y=0; };
struct Result {
    bool ok=false;
    std::string error, report;
    matjson::Value objects=matjson::Value::array();
    matjson::Value metadata=matjson::Value::object();
    matjson::Value source;
};
// Minimal field edits avoid re-emitting (and accidentally reverting) a large
// source after every validation or visual review. No edits touch the live draft.
inline matjson::Value resolveSource(matjson::Value const& request,matjson::Value const& sources,std::string& error) {
    auto patch=request["patch_of"].asString();if(!patch)return request;
    if(!sources.contains(patch.unwrap())) {error="Unknown patch_of scene. Call get_scene first.";return {};}
    auto out=sources[patch.unwrap()];
    if(!out.isObject()||!out["nodes"].isArray()) {error="Stored scene source is invalid.";return {};}
    if(request["set"].isObject())for(auto const& v:request["set"])if(auto key=v.getKey()) {
        if(*key!="x0"&&*key!="span"&&*key!="palette"&&*key!="cues"&&*key!="raster_step"&&*key!="anchors") {error="Root set supports x0,span,palette,cues,raster_step,anchors only.";return {};}
        out[*key]=v;
    }
    if(auto name=request["name"].asString())out["name"]=name.unwrap();
    if(request.contains("node_edits")) {
        if(!request["node_edits"].isArray()||request["node_edits"].size()>128) {error="node_edits must be an array with at most 128 edits.";return {};}
        for(auto const& edit:request["node_edits"]) {
            auto index=edit["index"].asInt();
            if(!index||index.unwrap()<0||size_t(index.unwrap())>=out["nodes"].size()||!edit["set"].isObject()) {error="node_edits needs a valid zero-based index and set object.";return {};}
            for(auto const& value:edit["set"])if(auto key=value.getKey())out["nodes"][size_t(index.unwrap())][*key]=value;
        }
    }
    if(request.contains("remove_nodes")) {
        if(!request["remove_nodes"].isArray()) {error="remove_nodes must be an index array.";return {};}
        std::set<size_t> removed;
        for(auto const& value:request["remove_nodes"]) {auto index=value.asInt();if(!index||index.unwrap()<0||size_t(index.unwrap())>=out["nodes"].size()){error="Invalid remove_nodes index.";return {};}removed.insert(size_t(index.unwrap()));}
        auto nodes=matjson::Value::array();for(size_t i=0;i<out["nodes"].size();++i)if(!removed.contains(i))nodes.push(out["nodes"][i]);out["nodes"]=nodes;
    }
    if(request.contains("append_nodes")) {
        if(!request["append_nodes"].isArray()||request["append_nodes"].size()>128) {error="append_nodes must be a bounded array.";return {};}
        for(auto const& node:request["append_nodes"])out["nodes"].push(node);
    }
    return out;
}
inline std::string string(matjson::Value const& v, char const* key, std::string fallback={}) {
    auto s=v[key].asString(); return s?s.unwrap():fallback;
}
inline bool number(matjson::Value const& v,char const* key,double& out,double fallback=0) {
    if(!v.contains(key)) {out=fallback;return true;}
    auto n=v[key].asDouble();if(!n || !std::isfinite(n.unwrap())) return false;
    out=n.unwrap();return true;
}
inline bool cueEasing(matjson::Value const& cue,double& out) {
    auto text=cue["easing"].asString();
    if(!text)return number(cue,"easing",out)&&out>=0&&out<=18&&std::floor(out)==out;
    std::string name;for(unsigned char c:text.unwrap())if(c!='_'&&c!='-'&&c!=' ')name+=char(c>='A'&&c<='Z'?c-'A'+'a':c);
    if(name=="linear"){out=0;return true;}
    // Exact order of EasingType in the pinned2.2081 bindings,0..18.
    static constexpr std::array<std::string_view,19> names={"none","easeinout","easein","easeout","elasticinout","elasticin","elasticout","bounceinout","bouncein","bounceout","exponentialinout","exponentialin","exponentialout","sineinout","sinein","sineout","backinout","backin","backout"};
    for(size_t i=0;i<names.size();++i)if(names[i]==name){out=double(i);return true;}
    return false;
}
inline std::string conflictingOwner(matjson::Value const& source,matjson::Value const& applied) {
    auto name=string(source,"name");
    if(name.empty()||!applied.isObject()||applied.contains(name))return {};
    double x=0,span=0;if(!number(source,"x0",x)||!number(source,"span",span)||span<=0)return {};
    for(auto const& other:applied)if(auto key=other.getKey()) {
        double ox=0,os=0;if(!number(other,"x0",ox)||!number(other,"span",os)||os<=0)continue;
        double overlap=std::min(x+span,ox+os)-std::max(x,ox);
        if(std::abs(x-ox)<=60 && overlap>=std::min(span,os)*.8)return *key;
    }
    return {};
}
inline void reserveGroups(matjson::Value const& objects,std::set<int>& used) {
    if(!objects.isArray())return;
    for(auto const& o:objects) {
        for(auto key:{"target_group","center_group"}) {auto n=o[key].asInt();if(n)used.insert(int(n.unwrap()));}
        if(o["groups"].isArray()) for(auto const& v:o["groups"]) {auto n=v.asInt();if(n)used.insert(int(n.unwrap()));}
    }
}
inline void reserveColors(matjson::Value const& objects,std::set<int>& used) {
    if(!objects.isArray())return;
    for(auto const& object:objects)for(auto key:{"color_channel","detail_color_channel","target_color_channel","copy_color_id"}) {
        auto value=object[key].asInt();if(value&&value.unwrap()>0&&value.unwrap()<1000)used.insert(int(value.unwrap()));
    }
}
inline bool hex(std::string const& s) {
    return s.size()==6 && std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F');});
}
inline double luminance(std::string const& s) {
    auto digit=[](char c){return c<='9'?c-'0':(c>='a'?c-'a':c-'A')+10;};
    double value=0;int i=0;
    for(double weight:{.2126,.7152,.0722}) {double c=(16*digit(s[i])+digit(s[i+1]))/255.;value+=weight*(c<=.04045?c/12.92:std::pow((c+.055)/1.055,2.4));i+=2;}
    return value;
}
inline Result compile(matjson::Value const& input,std::set<int> used={},matjson::Value const& previousMetadata=matjson::Value::object(),std::set<int> usedColors={}) {
    Result r;r.source=input;
    auto fail=[&](std::string error)->Result {r.error=std::move(error);r.objects=matjson::Value::array();return r;};
    if(!input["nodes"].isArray()||input["nodes"].size()==0||input["nodes"].size()>128)return fail("nodes must contain 1..128 authored shapes/assets.");
    // Reserve six native draw orders per authored part. Internal bevel/face
    // offsets must never occlude a later window/kit merely because both had
    // the default order=0. Rank explicit order first, then stable source order.
    std::map<std::pair<double,int>,int> orderedParts;
    for(size_t i=0;i<input["nodes"].size();++i) {
        double authoredOrder=0;
        if(!number(input["nodes"][i],"order",authoredOrder)||std::abs(authoredOrder)>50)
            return fail("Part order must be a finite number in -50..50.");
        orderedParts[{authoredOrder,int(i)}]=0;
    }
    std::vector<int> partOrders(input["nodes"].size());int partRank=0;
    for(auto const& [key,unused]:orderedParts)partOrders[key.second]=6*partRank++;
    std::string expansionError;matjson::Value connected;
    if(!anchors::expand(input,connected,expansionError))return fail(expansionError);
    auto spec=assets::expand(connected,previousMetadata,expansionError);
    if(!expansionError.empty())return fail(expansionError);
    auto name=string(spec,"name"); double x0=0,span=0;
    if(name.empty()||name.size()>64||!number(spec,"x0",x0)||x0<0||x0>1e6||!number(spec,"span",span)||span<300||span>3000)
        return fail("Scene requires name (1..64 characters), x0>=0 and span=300..3000.");
    if(!spec["nodes"].isArray()||spec["nodes"].size()==0||spec["nodes"].size()>2048)
        return fail("Lowered scene exceeds 2048 primitives; simplify assets or split the scene.");
    double rasterStep=3;
    if(!number(spec,"raster_step",rasterStep,3)||rasterStep<1||rasterStep>3)
        return fail("raster_step must be finite and in1..3 world units; nothing applied.");
    struct Role {char const* name;int channel;char const* initial;};
    constexpr std::array<Role,8> roles={{{"background",1000,"091529"},{"ground",1001,"172B42"},{"body",2,"29536D"},{"shadow",3,"142B43"},{"edge",10,"78DFEC"},{"accent",12,"FFCE76"},{"distant",13,"1A354F"},{"hazard",11,"F2FAFF"}}};
    std::map<std::string,int> channels;std::map<std::string,std::string> palette;
    auto colors=matjson::Value::array();
    if(previousMetadata["default_colors"].isArray())for(auto const& entry:previousMetadata["default_colors"]) {
        auto channel=entry["channel"].asInt();if(channel&&channel.unwrap()>0&&channel.unwrap()<1000)usedColors.insert(int(channel.unwrap()));
    }
    auto registry=previousMetadata["scene_color_channels"];
    if(!registry.isObject())registry=matjson::Value::object();
    std::set<int> registeredChannels;
    for(auto const& entry:registry)if(auto key=entry.getKey()) {
        auto channel=entry.asInt();
        if(!hex(*key)||!channel||channel.unwrap()<14||channel.unwrap()>999||!registeredChannels.insert(int(channel.unwrap())).second)
            return fail("Stored material color registry is invalid; no changes applied.");
        usedColors.insert(int(channel.unwrap()));
    }
    for(auto const& role:roles) {
        channels[role.name]=role.channel;std::string color=role.initial;
        auto c=matjson::Value::object();
        if(previousMetadata["default_colors"].isArray())for(auto const& previous:previousMetadata["default_colors"]) {
            auto ch=previous["channel"].asInt();if(ch&&ch.unwrap()==role.channel) {
                c=previous;auto s=string(previous,"color");if(s.starts_with('#'))s.erase(0,1);if(hex(s))color=s;
            }
        }
        if(spec["palette"].contains(role.name)) {
            color=string(spec["palette"],role.name);if(color.starts_with('#'))color.erase(0,1);
            if(!hex(color))return fail(std::string("Invalid palette hex for ")+role.name);
        }
        palette[role.name]=color;
        c["channel"]=role.channel;c["color"]="#"+color;colors.push(c);
    }
    // Fill missing native environment channels once; respect explicit colors.
    // Otherwise GD's blue Ground2/middleground leaks through an authored palette.
    for(auto const& [channel,role]:std::array<std::pair<int,const char*>,3>{{{1009,"ground"},{1013,"background"},{1014,"background"}}}) {
        bool explicitColor=false;
        if(previousMetadata["default_colors"].isArray())for(auto const& previous:previousMetadata["default_colors"])
            if(previous["channel"].asInt().unwrapOr(0)==channel){explicitColor=true;break;}
        if(!explicitColor){auto color=matjson::Value::object();color["channel"]=channel;color["color"]="#"+palette[role];colors.push(color);}
    }
    if(spec["palette"].isObject())for(auto const& v:spec["palette"])if(auto key=v.getKey();key&&!channels.contains(*key))return fail("Unknown palette role: "+*key);
    double hazard=luminance(palette["hazard"]),bg=luminance(palette["background"]),ground=luminance(palette["ground"]);
    if((std::max(hazard,bg)+.05)/(std::min(hazard,bg)+.05)<4 || (std::max(hazard,ground)+.05)/(std::min(hazard,ground)+.05)<3)
        return fail("Hazard palette lacks contrast against background/ground. Use a separate brighter hazard role; no change applied.");
    std::set<std::string> literalColors;std::string colorError;int nextColor=14;
    auto resolveColor=[&](std::string const& name) {
        if(channels.contains(name))return channels[name];
        auto value=name;if(value.starts_with('#'))value.erase(0,1);
        if(!hex(value)) {colorError="Unknown palette role/color '"+name+"'. Use a role or six-digit #RRGGBB literal.";return 0;}
        for(char& c:value)if(c>='a'&&c<='f')c=char(c-'a'+'A');
        if(literalColors.insert(value).second&&literalColors.size()>32) {colorError="At most 32 distinct material color literals per scene.";return 0;}
        int id=0;
        if(auto existing=registry[value].asInt())id=int(existing.unwrap());
        else {
            while(nextColor<=999&&usedColors.contains(nextColor))++nextColor;
            if(nextColor>999) {colorError="No unused material color channel remains in 14..999.";return 0;}
            id=nextColor++;usedColors.insert(id);registry[value]=id;
        }
        bool present=false;for(auto const& entry:colors)if(entry["channel"].asInt().unwrapOr(0)==id){present=true;break;}
        if(!present) {auto entry=matjson::Value::object();entry["channel"]=id;entry["color"]="#"+value;colors.push(entry);}
        channels[name]=id;return id;
    };
    std::map<std::string,int> groups;
    int next=1;
    auto allocate=[&](){while(next<=9999&&used.contains(next))++next;if(next>9999)return 0;used.insert(next);return next++;};
    auto groupID=[&](std::string const& group){auto it=groups.find(group);if(it!=groups.end())return it->second;int id=allocate();groups[group]=id;return id;};
    std::string error,currentPart;int currentNode=-1;
    auto emit=[&](double x,double y,double w,double h,double angle,int channel,int layer,int order,int group,char const* type="block_colored_inner_square") {
        if(!error.empty())return;
        const bool fineStrip=std::string_view(type)=="obj_thin_line_half";
        const double baseWidth=fineStrip?15.:30.,baseHeight=fineStrip?1.:30.;
        if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(w)||!std::isfinite(h)||w<baseWidth*.1||h<baseHeight*.1||w>baseWidth*9.+.001||h>baseHeight*9.+.001||x<0||x>span||y<0||y>600||group==0) {error="Expanded geometry outside local X=0..span, Y=0..600, group space, or supported scale. Check shape bounds.";return;}
        if(r.objects.size()>=8192) {error="Scene exceeds 8192 emitted objects. Increase raster_step toward3 for broad forms, simplify shapes or split the scene; no truncation applied.";return;}
        auto o=matjson::Value::object();if(fineStrip){o["eai_native_w"]=w;o["eai_native_h"]=h;}o["type"]=type;o["x"]=x0+x;o["y"]=y;o["scale_x"]=w/baseWidth;o["scale_y"]=h/baseHeight;o["rotation"]=angle;
        o["color_channel"]=channel;o["detail_color_channel"]=channel;o["no_touch"]=true;o["no_glow"]=true;o["dont_fade"]=true;o["dont_enter"]=true;o["z_layer"]=layer;o["z_order"]=order;o["editor_layer"]=2;
        o["groups"]=matjson::Value::array();o["groups"].push(group);o["eai_scene"]=name;o["eai_part"]=currentPart;o["eai_node"]=currentNode;r.objects.push(o);
    };
    auto beam=[&](Point a,Point b,double width,int channel,int layer,int order,int group) {
        double len=std::hypot(b.x-a.x,b.y-a.y);if(len<.01)return;
        if(len>6000) {error="Path segment too long.";return;}
        int count=std::max(1,int(std::ceil(len/240.)));double angle=-std::atan2(b.y-a.y,b.x-a.x)*180./3.141592653589793;
        // Native square caps cover short chords without moving their centerline.
        // Oversampled foliage curves can have <3u chords; those are valid strokes.
        for(int i=0;i<count;++i) {double t=(i+.5)/count;emit(a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,std::max(3.,len/count),width,angle,channel,layer,order,group);}
    };
    auto rect=[&](double cx,double cy,double w,double h,int color,int layer,int order,int group) {
        int nx=int(std::ceil(w/240)),ny=int(std::ceil(h/240));
        for(int i=0;i<nx;++i)for(int j=0;j<ny;++j)
            emit(cx-w/2+(i+.5)*w/nx,cy-h/2+(j+.5)*h/ny,w/nx,h/ny,0,color,layer,order,group);
    };
    size_t clipped=0,nodeIndex=0;
    for(auto const& n:spec["nodes"]) {
        ++nodeIndex;auto shape=string(n,"shape"),color=string(n,"color","body"),group=string(n,"group","structure");
        currentPart=group;currentNode=int(n["__source_node"].asInt().unwrapOr(int(nodeIndex)-1));
        if(group.empty()||group.size()>64||color=="hazard")return fail("Node index "+std::to_string(currentNode)+" (group="+group+", color="+color+"): group must be 1..64 characters; the hazard role is reserved for gameplay.");
        if(n.contains("color")&&!n["color"].isString())return fail("Node index "+std::to_string(currentNode)+": color must be a palette role or #RRGGBB string.");
        int channel=resolveColor(color);if(!channel)return fail("Node index "+std::to_string(currentNode)+": "+colorError);
        auto failNode=[&](std::string message) {return fail("Node index "+std::to_string(currentNode)+" (group="+group+", shape="+shape+"): "+message);};
        int id=groupID(group),layer=-1;auto layerName=string(n,"layer","structure");
        if(layerName=="distant")layer=-5;else if(layerName=="back")layer=-3;else if(layerName=="front")layer=1;else if(layerName!="structure")return failNode("Unknown layer: "+layerName);
        double x,y,w,h,radius,start,sweep,order,count,dx,dy;
        if(!number(n,"x",x)||!number(n,"y",y)||!number(n,"w",w,30)||!number(n,"h",h,30)||!number(n,"radius",radius,30)||!number(n,"start",start)||!number(n,"sweep",sweep,360)||!number(n,"order",order)||!number(n["repeat"],"count",count,1)||!number(n["repeat"],"dx",dx)||!number(n["repeat"],"dy",dy)||count<1||count>16||std::floor(count)!=count||std::abs(order)>50)
            return failNode("Node index "+std::to_string(currentNode)+": invalid numeric field/repeat.");
        if(currentNode<0 || size_t(currentNode)>=partOrders.size())return failNode("Invalid authored part index.");
        auto plane=n["__plane_order"].asInt().unwrapOr(0);
        if(plane<0||plane>1||(plane&&shape!="polygon"))return failNode("Invalid internal plane order.");
        order=partOrders[currentNode]+plane;
        double width;if(!number(n,"width",width,6)||width<3||width>90)return failNode("Stroke width must be 3..90.");
        std::vector<Point> points;
        if(shape=="path"||shape=="beam"||shape=="polygon"||shape=="curve") {
            if(!n["points"].isArray()||n["points"].size()<2||n["points"].size()>128)return failNode("points must contain 2..128 [x,y] pairs; received "+std::to_string(n["points"].size())+". Split long silhouettes into adjacent nodes if needed.");
            for(auto const& p:n["points"]) {if(!p.isArray()||p.size()!=2)return failNode("Invalid point pair.");auto px=p[0].asDouble(),py=p[1].asDouble();if(!px||!py||!std::isfinite(px.unwrap())||!std::isfinite(py.unwrap()))return failNode("Points must be finite numbers.");points.push_back({px.unwrap(),py.unwrap()});}
            if(shape=="polygon"&&points.size()<3)return failNode("Polygon requires at least 3 points.");
            if(shape=="curve") {
                if(points.size()!=4)return failNode("Cubic curve needs exactly FOUR [x,y] control points.");
                double endWidth;if(!number(n,"end_width",endWidth,width)||endWidth<3||endWidth>90)return failNode("Curve end_width must be 3..90.");
            }
        } else if(shape!="rect"&&shape!="panel"&&shape!="arc"&&shape!="disc"&&shape!="object")return failNode("Unknown shape: "+shape);
        for(int repeat=0;repeat<int(count);++repeat) {
            double ox=repeat*dx,oy=repeat*dy;
            double minX=x+ox,maxX=minX,minY=y+oy,maxY=minY;
            if(!points.empty()) {minX=minY=std::numeric_limits<double>::max();maxX=maxY=-minX;for(auto p:points){minX=std::min(minX,p.x+ox);maxX=std::max(maxX,p.x+ox);minY=std::min(minY,p.y+oy);maxY=std::max(maxY,p.y+oy);}}
            if(shape=="rect"||shape=="panel"||shape=="object") {
                if(w<3||h<3||w>3000||h>600)return failNode("rect requires w=3..3000, h=3..600.");
                auto anchor=string(n,"anchor","center");
                if(anchor=="bottom_left") {minX+=w/2;maxX+=w/2;minY+=h/2;maxY+=h/2;}
                else if(anchor=="top_left") {minX+=w/2;maxX+=w/2;minY-=h/2;maxY-=h/2;}
                else if(anchor!="center")return failNode("rect anchor must be center,bottom_left,top_left.");
                minX-=w/2;maxX+=w/2;minY-=h/2;maxY+=h/2;
            }
            if(shape=="arc"||shape=="disc") {if(radius<3||radius>300||std::abs(start)>36000||std::abs(sweep)>360)return failNode("Invalid radius/start/sweep.");minX-=radius;maxX+=radius;minY-=radius;maxY+=radius;}
            if(minX<0||maxX>span||minY<0||maxY>600)return failNode("Node index "+std::to_string(currentNode)+" ("+group+") has bounds X=["+std::to_string(minX)+","+std::to_string(maxX)+"], Y=["+std::to_string(minY)+","+std::to_string(maxY)+"]. Required X=[0,"+std::to_string(span)+"], Y=[0,600]. Patch this node's coordinates/size/anchor; nothing was shifted or applied.");
            if(maxY>320)++clipped;
            if(shape=="panel") {
                double bevel,inset,divisions;
                for(auto* field:{"edge_color","shadow_color","inset_color"})
                    if(n.contains(field)&&!n[field].isString())return failNode(std::string(field)+" must be a palette role or #RRGGBB string.");
                if(w<12||h<12||!number(n,"bevel",bevel,std::clamp(std::min(w,h)/12.,3.,6.))||
                   !number(n,"inset",inset,std::clamp(std::min(w,h)/6.,4.,18.))||
                   !number(n,"divisions",divisions,1)||bevel<3||bevel>18||inset<3||inset>60||
                   2*std::max(bevel,inset)>std::min(w,h)-6||divisions<1||divisions>8||std::floor(divisions)!=divisions)
                    return failNode("Panel needs w/h>=12, bevel=3..18, inset=3..60 fitting its face, divisions INTEGER=1..8.");
                if(n.contains("bolts")&&!n["bolts"].isBool())return failNode("Panel bolts must be boolean.");
                auto base=palette.contains(color)?palette[color]:color;if(base.starts_with('#'))base.erase(0,1);
                auto shade=[&](double factor) {
                    constexpr char digits[]="0123456789ABCDEF";std::string out="#";
                    auto value=[](char c){return c<='9'?c-'0':(c>='a'?c-'a':c-'A')+10;};
                    for(size_t i=0;i<6;i+=2){int v=std::clamp(int(std::lround((value(base[i])*16+value(base[i+1]))*factor)),0,255);out+=digits[v/16];out+=digits[v%16];}
                    return out;
                };
                int edge=resolveColor(string(n,"edge_color",shade(1.22))),shadow=resolveColor(string(n,"shadow_color",shade(.48))),face=resolveColor(string(n,"inset_color",shade(.78)));
                if(!edge||!shadow||!face)return failNode(colorError);
                if(string(n,"edge_color")=="hazard"||string(n,"shadow_color")=="hazard"||string(n,"inset_color")=="hazard")return failNode("Panel scenery cannot use the reserved hazard role.");
                double cx=(minX+maxX)/2,cy=(minY+maxY)/2;int z=int(order);
                rect(cx,cy,w,h,channel,layer,z,id);
                rect(cx,maxY-bevel/2,w,bevel,edge,layer,z+1,id);
                rect(minX+bevel/2,cy,bevel,h,edge,layer,z+1,id);
                rect(cx,minY+bevel/2,w,bevel,shadow,layer,z+2,id);
                rect(maxX-bevel/2,cy,bevel,h,shadow,layer,z+2,id);
                double innerW=w-2*inset,innerH=h-2*inset;
                if(innerW/divisions<6)return failNode("Panel divisions leave less than 6u per face.");
                rect(cx,cy,innerW,innerH,face,layer,z+3,id);
                for(int seam=1;seam<int(divisions);++seam)
                    rect(minX+inset+seam*innerW/divisions,cy,3,innerH,shadow,layer,z+4,id);
                if(!n.contains("bolts")||n["bolts"].asBool().unwrapOr(false))
                    for(double bx:{minX+bevel/2,maxX-bevel/2})for(double by:{minY+bevel/2,maxY-bevel/2})
                        emit(bx,by,3,3,0,shadow,layer,z+4,id,"obj_circle");
            } else if(shape=="object") {
                auto objectID=n["id"].asInt();double rotation;
                if(!objectID || objectID.unwrap()<1 || objectID.unwrap()>10000 || w>270 || h>270 || !number(n,"rotation",rotation) || std::abs(rotation)>36000)
                    return failNode("Native decoration needs id=1..10000, w/h=3..270 and finite rotation.");
                emit((minX+maxX)/2,(minY+maxY)/2,w,h,rotation,channel,layer,int(order),id);
                if(!error.empty())return failNode(error);
                auto& object=r.objects[r.objects.size()-1];object.erase("type");object["id"]=objectID.unwrap();object["eai_native_part"]=true;
                if(n.contains("detail_color")) {
                    if(!n["detail_color"].isString()||string(n,"detail_color")=="hazard")return failNode("Native detail_color must be a scenery palette role or #RRGGBB.");
                    int detail=resolveColor(string(n,"detail_color"));if(!detail)return failNode(colorError);
                    object["detail_color_channel"]=detail;
                }
                auto sizeMode=string(n,"size_mode","nominal");
                if((n.contains("size_mode")&&!n["size_mode"].isString())||(sizeMode!="nominal"&&sizeMode!="bounds"))return failNode("Native size_mode must be nominal or bounds.");
                if(sizeMode=="bounds") {object["eai_requested_w"]=w;object["eai_requested_h"]=h;}
                for(auto* field:{"flip_x","flip_y"})if(n.contains(field)) {
                    auto flag=n[field].asBool();if(!flag)return failNode("Native flip fields must be booleans.");object[field]=flag.unwrap();
                }
            } else if(shape=="curve") {
                double length=0,endWidth=width;number(n,"end_width",endWidth,width);
                for(int i=1;i<4;++i)length+=std::hypot(points[i].x-points[i-1].x,points[i].y-points[i-1].y);
                if(length<3)return failNode("Curve control polygon must have nonzero length >=3u.");
                int segments=std::clamp(int(std::ceil(length/15.)),4,64);
                Point previous{points[0].x+ox,points[0].y+oy};
                for(int i=1;i<=segments;++i) {
                    double t=double(i)/segments,u=1-t;
                    Point point{u*u*u*points[0].x+3*u*u*t*points[1].x+3*u*t*t*points[2].x+t*t*t*points[3].x+ox,
                        u*u*u*points[0].y+3*u*u*t*points[1].y+3*u*t*t*points[2].y+t*t*t*points[3].y+oy};
                    beam(previous,point,width+(endWidth-width)*(t-.5/segments),channel,layer,int(order),id);previous=point;
                    // The native 30u circle closes the wedge between adjacent
                    // strips. 1764 is only8u and cannot use nominal30u scaling.
                    double joinWidth=width+(endWidth-width)*t;
                    if(i<segments)emit(point.x,point.y,joinWidth,joinWidth,0,channel,layer,int(order),id,"obj_circle");
                }
            } else if(shape=="rect") {
                int cols=int(std::ceil(w/240)),rows=int(std::ceil(h/240));
                for(int a=0;a<cols;++a)for(int b=0;b<rows;++b)emit(minX+(a+.5)*w/cols,minY+(b+.5)*h/rows,w/cols,h/rows,0,channel,layer,int(order),id);
            } else if(shape=="disc") {if(radius>135)return failNode("Disc radius is at most 135; use arcs for larger circles.");emit(x+ox,y+oy,radius*2,radius*2,0,channel,layer,int(order),id,"obj_circle");}
            else if(shape=="arc") {
                int segments=std::max(1,int(std::ceil(std::abs(sweep)*radius*3.141592653589793/180./std::max(3.,std::min(12.,width*1.5)))));
                Point previous;for(int i=0;i<=segments;++i){double a=(start+sweep*i/segments)*3.141592653589793/180.;Point p{x+ox+radius*std::cos(a),y+oy+radius*std::sin(a)};if(i)beam(previous,p,width,channel,layer,int(order),id);if(i>0&&i<segments)emit(p.x,p.y,width,width,0,channel,layer,int(order),id,"obj_circle");previous=p;}
            } else if(shape=="polygon") {
                // Even/odd scan conversion also supports concave silhouettes.
                // Asset-generated small leaf highlights need the native 1u
                // strip even when the broader scene uses a coarser fill.
                double fillStep=n["__asset_fine_fill"].asBool().unwrapOr(false)?1.:rasterStep;
                int rows=std::max(1,int(std::floor((maxY-minY)/fillStep)));double step=(maxY-minY)/rows;
                if(step<fillStep)return failNode("Polygon height must reach raster_step; use a smaller step for fine silhouettes.");
                const bool fine=step<3;const double minWidth=fine?1.5:3.,maxWidth=fine?135.:240.;
                for(int row=0;row<rows;++row) {
                    double scan=minY+(row+.5)*step;
                    auto crossSection=[&](double height) {
                        std::vector<double> hits;
                        for(size_t i=0;i<points.size();++i){auto a=points[i],b=points[(i+1)%points.size()];a.y+=oy;b.y+=oy;if((a.y>height)==(b.y>height))continue;hits.push_back(a.x+ox+(height-a.y)*(b.x-a.x)/(b.y-a.y));}
                        std::sort(hits.begin(),hits.end());return hits;
                    };
                    auto intersections=crossSection(scan),lower=crossSection(scan-step*.499),upper=crossSection(scan+step*.499);
                    for(size_t i=0;i+1<intersections.size();i+=2) {
                        double left=intersections[i],right=intersections[i+1];
                        // Cover the whole band, not only its center line. Thin
                        // diagonal leaflets otherwise disappear or fragment
                        // into disconnected fragments between sampled bands.
                        for(auto const* edge:{&lower,&upper})if(edge->size()==intersections.size()) {
                            left=std::min(left,(*edge)[i]);right=std::max(right,(*edge)[i+1]);
                        }
                        double center=(left+right)/2,length=std::max(minWidth,right-left);
                        int parts=int(std::ceil(length/maxWidth));for(int j=0;j<parts;++j)emit(center-length/2+(j+.5)*length/parts,scan,length/parts,step,0,channel,layer,int(order),id,fine?"obj_thin_line_half":"block_colored_inner_square");
                    }
                }
            } else {
                for(size_t i=1;i<points.size();++i)beam({points[i-1].x+ox,points[i-1].y+oy},{points[i].x+ox,points[i].y+oy},width,channel,layer,int(order),id);
                auto closed=n["closed"].asBool();if(closed&&closed.unwrap())beam({points.back().x+ox,points.back().y+oy},{points.front().x+ox,points.front().y+oy},width,channel,layer,int(order),id);
            }
            if(!error.empty())return failNode("Node index "+std::to_string(currentNode)+": "+error);
        }
    }
    auto trigger=[&](std::string const& type,int target){auto o=matjson::Value::object();o["type"]=type;o["x"]=x0;o["y"]=0;o["target_group"]=target;o["eai_scene"]=name;return o;};
    if(spec.contains("cues")&&(!spec["cues"].isArray()||spec["cues"].size()>128))return fail("cues must be an array of at most 128 timed effects.");
    size_t cues=0;
    if(spec["cues"].isArray()) for(auto const& cue:spec["cues"]) {
        ++cues;auto kind=string(cue,"kind"),target=string(cue,"target");double at,duration,easing;
        if(!groups.contains(target))return fail("Cue target has no shapes in this scene: "+target);
        auto cuePrefix="Cue index "+std::to_string(cues-1)+" target='"+target+"': ";
        if(!number(cue,"at",at)||at<0||at>span/311.58)return fail(cuePrefix+"invalid .at="+cue["at"].dump()+"; use numeric local seconds0.."+std::to_string(span/311.58)+" (span/311.58 at normal1x). No changes applied.");
        if(!number(cue,"duration",duration,kind=="alpha"&&at==0?0:.5)||duration<0||duration>30)return fail(cuePrefix+"invalid .duration="+cue["duration"].dump()+"; use finite numeric0..30 seconds. No changes applied.");
        if(!cueEasing(cue,easing))return fail(cuePrefix+"invalid .easing="+cue["easing"].dump()+"; use INTEGER0..18 or a supported native name such as linear/easeInOut/easeOut. The cue's .at is valid; do not move its timing to repair easing. No changes applied.");
        if(kind!="move"&&kind!="rotate"&&kind!="alpha"&&kind!="pulse")return fail("Unknown cue kind: "+kind);
        auto o=trigger("effect_"+kind+"_trigger",groups[target]);o["duration"]=duration;o["easing"]=easing;
        if(kind=="move") {double mx,my;if(!number(cue,"dx",mx)||!number(cue,"dy",my)||std::abs(mx)>300||std::abs(my)>300)return fail("Move deltas must be finite and within +/-300u.");o["move_x"]=mx;o["move_y"]=my;}
        else if(kind=="alpha") {double value;if(!number(cue,"value",value,1)||value<0||value>1)return fail("Alpha value must be 0..1.");o["opacity"]=value;}
        else if(kind=="rotate") {
            auto const& p=cue["pivot"];if(!p.isArray()||p.size()!=2)return fail("Rotate requires explicit pivot:[localX,worldY].");auto px=p[0].asDouble(),py=p[1].asDouble();double degrees;
            if(!px||!py||!std::isfinite(px.unwrap())||!std::isfinite(py.unwrap())||px.unwrap()<0||px.unwrap()>span||py.unwrap()<0||py.unwrap()>600||!number(cue,"degrees",degrees)||std::abs(degrees)>3600)return fail("Invalid rotation pivot/degrees.");
            int pivot=allocate();emit(px.unwrap(),py.unwrap(),3,3,0,channels["shadow"],-5,0,pivot,"obj_circle");
            auto hide=trigger("effect_alpha_trigger",pivot);hide["opacity"]=0;hide["duration"]=0;r.objects.push(hide);o["center_group"]=pivot;o["degrees"]=degrees;
        } else {
            auto color=string(cue,"hex","FFFFFF");if(color.starts_with('#'))color.erase(0,1);if(!hex(color))return fail("Invalid pulse hex.");
            auto rgb=matjson::Value::array();auto d=[](char c){return c<='9'?c-'0':(c>='a'?c-'a':c-'A')+10;};for(int i=0;i<6;i+=2)rgb.push(16*d(color[i])+d(color[i+1]));o["color"]=rgb;
            for(auto const& field: {"fade_in","hold","fade_out"}) {double value;if(!number(cue,field,value,std::string_view(field)=="hold"?.15:.3)||value<0||value>10)return fail("Pulse envelope must be 0..10 seconds.");o[field]=value;}
        }
        // Every independent cue gets a real receiver; Spawn never points at art.
        if(at>0) {int receiver=allocate();if(!receiver)return fail("No free group IDs.");o["spawn_triggered"]=true;o["groups"]=matjson::Value::array();o["groups"].push(receiver);auto spawn=trigger("effect_spawn_trigger",receiver);spawn["delay"]=at;r.objects.push(spawn);}
        r.objects.push(o);
    }
    if(!error.empty())return fail(error);
    if(r.objects.size()>8192)return fail("Scene exceeds 8192 objects including cues.");
    r.metadata["default_colors"]=colors;r.metadata["scene_color_channels"]=registry;
    r.ok=true;r.report="Compiled scene '"+name+"': "+std::to_string(input["nodes"].size())+" authored shapes/assets ("+std::to_string(spec["nodes"].size())+" lowered primitives), "+std::to_string(cues)+" timed cues, "+std::to_string(r.objects.size())+" native objects; private groups allocated without collisions. ";
    if(!literalColors.empty())r.report+=std::to_string(literalColors.size())+" material RGB fills mapped to private channels. ";
    if(clipped)r.report+=std::to_string(clipped)+" shape instances extend above grounded Y=320; inspect clipping. ";
    r.report+="Scenery is NoTouch. Geometry and cue wiring validated; artwork, moving occlusion and gameplay are not certified. Render this revision before extending.";
    return r;
}
// Native sprite construction/classification stays in the engine; the sizing
// calculation is pure and testable. Requested dimensions make resolution
// idempotent, including when a proposed scene is inspected more than once.
inline bool resolveNativeSize(matjson::Value& object,double spriteW,double spriteH,std::string& error) {
    if(!std::isfinite(spriteW)||!std::isfinite(spriteH)||spriteW<=0||spriteH<=0) {error="Native sprite has no finite positive frame dimensions.";return false;}
    double sx=1,sy=1;number(object,"scale_x",sx,1);number(object,"scale_y",sy,1);
    if(object.contains("eai_requested_w")||object.contains("eai_requested_h")) {
        double w=0,h=0;
        if(!number(object,"eai_requested_w",w)||!number(object,"eai_requested_h",h)||w<=0||h<=0) {error="Missing positive requested native dimensions.";return false;}
        sx=w/spriteW;sy=h/spriteH;
    }
    if(!std::isfinite(sx)||!std::isfinite(sy)||sx<.1||sy<.1||sx>10||sy>10) {error="Requested dimensions exceed native per-axis scale .1..10. Choose a larger intrinsic part or a smaller requested size.";return false;}
    object["scale_x"]=sx;object["scale_y"]=sy;
    object["eai_native_w"]=spriteW*sx;object["eai_native_h"]=spriteH*sy;
    return true;
}

inline matjson::Value inspectParts(const matjson::Value& objects,const std::string& sceneName) {
    struct Part {double x0=1e30,y0=1e30,x1=-1e30,y1=-1e30;int count=0;std::set<int> nodes,layers,colors;};
    std::map<std::string,Part> parts;
    for(auto const& object:objects) {
        if(string(object,"eai_scene")!=sceneName || !object["eai_part"].isString())continue;
        auto& p=parts[string(object,"eai_part")];double x=0,y=0,sx=1,sy=1,angle=0;
        number(object,"x",x);number(object,"y",y);number(object,"scale_x",sx,1);number(object,"scale_y",sy,1);number(object,"rotation",angle);
        double c=std::abs(std::cos(angle*3.141592653589793/180)),d=std::abs(std::sin(angle*3.141592653589793/180));
        double frameW=30*sx,frameH=30*sy;
        number(object,"eai_native_w",frameW,frameW);number(object,"eai_native_h",frameH,frameH);
        double w=(frameW*c+frameH*d)/2,h=(frameW*d+frameH*c)/2;
        p.x0=std::min(p.x0,x-w);p.x1=std::max(p.x1,x+w);p.y0=std::min(p.y0,y-h);p.y1=std::max(p.y1,y+h);++p.count;
        double v=0;number(object,"eai_node",v,-1);p.nodes.insert(int(v));number(object,"z_layer",v);p.layers.insert(int(v));number(object,"color_channel",v);p.colors.insert(int(v));
    }
    auto rows=matjson::Value::array();
    for(auto const& [name,p]:parts) {
        auto row=matjson::Value::object();row["part"]=name;row["sprites"]=p.count;row["x0"]=p.x0;row["x1"]=p.x1;row["y0"]=p.y0;row["y1"]=p.y1;
        row["extends_above_grounded_view"]=p.y1>320;row["nodes"]=matjson::Value::array();row["z_layers"]=matjson::Value::array();row["material_channels"]=matjson::Value::array();
        for(auto n:p.nodes)row["nodes"].push(n);for(auto n:p.layers)row["z_layers"].push(n);for(auto n:p.colors)row["material_channels"].push(n);
        rows.push(std::move(row));
    }
    return rows;
}
} // namespace editorai::scene

// Scene preview.
namespace editorai::scene {
struct Preview {
    bool ok=false;std::string error;
    matjson::Value objects=matjson::Value::array(),metadata=matjson::Value::object();
    size_t candidateOffset=0;
};
// A detached reconstruction, never an applied scene, revision or native proof.
inline Preview preparePreview(matjson::Value const& source,matjson::Value const& draft,matjson::Value const& metadata) {
    Preview out;
    auto name=string(source,"name");
    auto conflict=conflictingOwner(source,metadata["scene_sources"]);
    if(!conflict.empty()){out.error="Preview overlaps another applied scene named '"+conflict+"'. Revise that named source instead of stacking a new name.";return out;}
    std::set<int> groups,colors;reserveGroups(draft,groups);reserveColors(draft,colors);
    auto compiled=compile(source,std::move(groups),metadata,std::move(colors));
    if(!compiled.ok){out.error=compiled.error;return out;}
    // Exclude this scene's previous artwork, retaining every other scene and
    // gameplay object. This is a proposed replacement, never an additive stamp.
    for(auto const& object:draft)if(string(object,"eai_scene")!=name)out.objects.push(object);
    out.candidateOffset=out.objects.size();
    for(auto const& object:compiled.objects)out.objects.push(object);
    out.metadata=metadata.isObject()?metadata:matjson::Value::object();
    for(auto const& value:compiled.metadata)if(auto key=value.getKey()) {
        if(*key=="default_colors"&&value.isArray()) {
            auto& palette=out.metadata["default_colors"];if(!palette.isArray())palette=matjson::Value::array();
            for(auto const& color:value) {
                bool found=false;
                for(auto& prior:palette)if(prior["channel"].asInt().unwrapOr(0)==color["channel"].asInt().unwrapOr(-1)){prior=color;found=true;break;}
                if(!found)palette.push(color);
            }
        } else out.metadata[*key]=value;
    }
    out.ok=true;return out;
}
}

// Scene proposal.
namespace editorai::scene {
enum class SourceKind { Invalid, Spec, Proposal };
struct SourceInput { SourceKind kind=SourceKind::Invalid;std::string text,error; };
// Some structured tool clients emit empty strings for every optional field.
// Treat those as omitted, while rejecting two actual sources or wrong types.
inline SourceInput sourceInput(matjson::Value const& args) {
    auto spec=args["spec"].asString(),proposal=args["proposal_name"].asString();
    if((!spec&&!args["spec"].isNull())||(!proposal&&!args["proposal_name"].isNull()))
        return {SourceKind::Invalid,{},"spec and proposal_name must be strings when supplied."};
    bool hasSpec=spec&&spec.unwrap().find_first_not_of(" \t\r\n")!=std::string::npos;
    bool hasProposal=proposal&&proposal.unwrap().find_first_not_of(" \t\r\n")!=std::string::npos;
    if(hasSpec==hasProposal)return {SourceKind::Invalid,{},"Provide one nonempty spec or proposal_name. Empty optional strings count as omitted."};
    if(hasSpec&&spec.unwrap().size()>100000)return {SourceKind::Invalid,{},"Scene source exceeds100KB; simplify it before applying."};
    if(hasProposal&&proposal.unwrap().size()>64)return {SourceKind::Invalid,{},"Proposal names are at most64 characters."};
    return {hasSpec?SourceKind::Spec:SourceKind::Proposal,hasSpec?spec.unwrap():proposal.unwrap(),{}};
}
// Unapplied artist work is advisory, bounded and tied to the draft it saw.
// A handle never skips the ordinary atomic compiler/native staging gates.
class ProposalStore {
    struct Entry { matjson::Value source; int revision; };
    std::map<std::string,Entry> m_entries;
public:
    bool put(matjson::Value const& source,int revision,std::string& error) {
        auto name=source["name"].asString();
        if(!source.isObject()||!name||name.unwrap().find_first_not_of(" \t\r\n")==std::string::npos||name.unwrap().size()>64||
           !source["nodes"].isArray()||source["nodes"].size()>256||source.dump().size()>100000||revision<0) {
            error="Artist proposal needs a bounded named scene source (<=256 nodes, <=100KB) and a valid base revision.";return false;
        }
        auto key=name.unwrap();
        if(!m_entries.contains(key)&&m_entries.size()>=40) {error="Artist proposal cache is full; repair an existing named scene.";return false;}
        m_entries.insert_or_assign(key,Entry{source,revision});error.clear();return true;
    }
    matjson::Value const* find(std::string const& name,int revision,std::string& error) const {
        auto it=m_entries.find(name);
        if(it==m_entries.end()){error="No stored artist proposal named '"+name+"'. Request scene_source from ask_subagent first, or provide spec explicitly.";return nullptr;}
        if(it->second.revision!=revision) {error="Artist proposal was based on draft revision "+std::to_string(it->second.revision)+", but the draft is now revision "+std::to_string(revision)+". Inspect get_scene and request an updated artist proposal; nothing applied.";return nullptr;}
        error.clear();return &it->second.source;
    }
    std::optional<int> revision(std::string const& name) const {
        auto it=m_entries.find(name);return it==m_entries.end()?std::nullopt:std::optional<int>{it->second.revision};
    }
    void erase(std::string const& name){m_entries.erase(name);}
    void clear(){m_entries.clear();}
};
}
