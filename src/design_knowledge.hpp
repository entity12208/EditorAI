#pragma once

#include <string_view>

namespace editorai {
// Author-written design guidance, not additional EAS syntax. Keep this shared by
// manual, buffered and tool generation. Research and validation: docs/level-design.md.
inline constexpr std::string_view LEVEL_DESIGN_GUIDANCE = R"design(
DESIGN WORKFLOW (guidance, not EAS commands):
Save motifs/issues with save_memory. Plan timed modes, control/difficulty and
entry/exit/recovery with plan_gameplay. Prototype risky transitions before art.
Beat motifs in plan_gameplay compile with inputs=planned; preserve manual/dual
controls via explicit arrays. Use development links for playable variation and
timing_ms/validate_gameplay for local probes. Test momentum and the first input
after each join. A beat grid is not measured song sync.
Use replace_draft_region for redesign, not stacked collision fixes. Changed geometry
invalidates earlier proof. Preserve requested interactions and later input controls.
compose_gameplay adds cube spikes; it does not design whole levels.
A route search minimizes changes, not boredom: its holds are diagnostics,
not an authored rhythm. Counts, speed and hazard density are not difficulty or fun.
Develop a motif: introduce, vary, combine, climax, recover. Vary terrain/height,
control lengths, release states and deliberate mechanics; avoid identical floor loops.
Difficulty: timing tolerance, control, decisions, recovery.
Probe early/late variants with named native diagnostics; inspect measured outcomes.
Keep interesting modes/orbs when static cube prediction refuses them.

FLOW AND MEMORY:
Flow develops a musical input motif through mode-specific controls,
airborne redirections, terrain changes and purposeful transitions. Keep momentum
and rhythmic continuity, with recovery. Calm sparse visuals are not flow gameplay;
fast portal spam or a ship coasting on the floor is not developed control. Single-mode
user requests take precedence over generic variety advice.
Memory teaches a consistent cue-to-action rule safely, varies its presentation,
then tests later recall. Define memory_rules teaching/recall windows and wrong_test.
Cues must be visible at phone/player scale, not editor-only/high-detail hints.
Visible-spike reactions alone are not memory; recall must need learned information.
Random hidden hazards without teaching are not learned rules.
Run the correct whole route, then run_native_replay(diagnostic=name) with one wrong
choice; change only its recall window. Earlier deaths/unchanged inputs do not count.
Diagnostics preserve intended controls but cannot qualify the correct path; replay
inputs=last afterward. For timing experiments, inputs=last plus shift_window and
shift_seconds varies an exact window without retyping the score. Inspect cue visibility/learnability and musicality in native frames.

GAMEPLAY MODE CONTRACTS:
Measured GD2.2081 Windows: normal1x cube, floor TOP Y=90, player center105,
speed~311.58u/s; fresh jump rise~63.85u, held automatic~66.36u. Prediction uses
240Hz, jump603.72u/s, gravity2799.36u/s2 and distinct fresh/held step order.
Inputs use native command steps; render sampling uses a separate clock.
Do NOT transfer these constants to mini, other modes, gravity, orbs/pads or timewarp.
Use get_playtest_trace and tune_native_inputs: bounded REAL timing trials, optional
required native interaction, preserving later controls while solving an early prefix.
- Cube: fixed arc; takeoff, landing and headroom must all clear.
- Orb: approach jump, RELEASE, fresh in-range activation tap. A press already used
  for a ground jump is not an extra air jump. Read native activation events/positions.
- Pad: automatic CONTACT, not activation tap. Jumping before it may skip contact;
  try a released approach and retest. A test ending before the pad proves nothing.
- Ship: momentum, shaped corridors and portal recovery; vary lift/release lengths.
- Ball: gravity swaps need reachable opposing surfaces and enough crossing time.
- UFO: discrete airborne jumps, purposeful click heights and early/late recovery.
- Wave: both diagonal hold/release segments and mini size need native checks.
- Robot: purposeful hold lengths, readable landings and release windows.
- Spider: instant vertical transfer needs opposing surfaces overlapping X.
- Swing: gravity changes retain momentum; allow room before direction reverses.
Check actual mode entry speed, size, gravity, held state and exit alignment. Dual
needs ONE compatible input score. Inspect native mode dwell/cadence, not placed portals.
A cube simulation is NOT proof of other modes or dual; use actual playtesting.

SYNC AND LEVEL TYPE:
Choose a few musical accents for controls, landings and effects; not every note
needs a hazard. Distinguish measured get_bpm/get_waveform from estimates. Integrate
speed, offsets, portals and direction: a constant X grid is not measured sync.
Platformer needs goals, navigation, return routes and safe retries; SECTION/META
cannot add unsupported mechanics. Wave and Swing are not available in platformer;
checkpoints require platformer. X-span is not platformer duration or completion.

ART AND IMPLEMENTATION:
Build a concrete place/silhouette around the route. Compose connected structure,
readable gameplay edges, quiet distance and one accent before detail. Explain
joints, supports and lighting; vary scale/perspective instead of stamping panels.
Floating forms need coherence, not compulsory supports. A layout request must stay a layout.
Separate background, structure, hazard-edge and accent palettes; focus contrast
on required inputs/landings.
- Modern/minimal: asymmetry, quiet space.
- Glow/neon: selective edges.
- Design/tech/industrial: functional joints.
- Art/nature: irregular connected silhouettes.
- Pixel/retro: consistent pixels/palette.
- Effect/abstract: evolving motion idea.
- Dark/horror: readable cues.
- Classic/simple: coherent rhythm.
Use catalog IDs/fields and native part previews.
Use notouch on decorative solids AND hazards. Passable is a one-way landing surface,
not collision-free scenery. Hiding/alpha changes visibility, NOT collision. Keep
required cues outside highdetail-only art. Separate motion/visibility groups and
initialize colors before use. z_layer: -5,-3,-1,0,1,3,5,7,9,11.
Initialize1000 BG,1001 ground,1009 ground2,1013/1014 middleground. Preview actual
environment textures with intended tints. Inspect intro/development/transitions/
climax/ending in native frames at player scale; overviews cannot establish
readability or trigger behavior. Distinguish UI/trails/blank capture cells
from scenery. A quiet transition is not missing art. Check occlusion, collisions,
accidental lulls and clutter; simplify instead of endlessly adding objects.
)design";

// Original observations/lessons, deliberately no copied level geometry. Historical
// examples are not templates or an assertion of present-day feature standards.
inline constexpr std::string_view RESEARCH_DESIGN_CARDS = R"cards(
NATIVE CHECK WORKFLOW: Store a phrase plan and intended controls, then call
validate_gameplay(duration=full) before artwork. It collects missing flow control
tests and restores intended playback automatically. Repair its actual findings;
do not keep resubmitting artwork after a gameplay gate. For a bypass, use
get_playtest_trace(diagnostic=name,time_start=...,time_end=...) to compare measured
paths before placing a repair. Test coverage and survival never certify quality.
Artwork can iterate before gameplay approval: artist proposals return a detached
static preview. Use render_level(proposal_name=...) to inspect an unapplied
candidate, then ask its scene_source artist to repair that same named source;
the artist receives its own source preview. Applying it still requires gameplay
checks, followed by actual native art/trigger review.
REFERENCE STUDY CARDS (lessons, not object templates):
- Creator School, Creating Gameplay / Consistency / Pacing: select a rhythmic input
  motif and develop it through a phrase. A new mode should use that mode's controls,
  not the same spike strip with a portal. Build recovery states; examine early/late
  inputs through subsequent landings. Hardness is control/timing, not hazard count.
- Launchpad: separate short action rhythms from their geometric realization;
  reuse and transform a phrase, with deliberate recovery. Its platformer-model
  playability guarantees do not transfer to Geometry Dash. Tanagra similarly
  conditions geometric patterns on movement constraints: use measured GD paths,
  not the paper's avatar constants. Creator School sync advice adds musical voice
  selection: follow a few meaningful notes/accents, not every percussion hit.
- Creator School, Blocks / Backgrounds / Details: start from essential landing and
  hazard edges. Make a base silhouette and value plan; add details that explain the
  subject. Backgrounds explore the theme differently. Air deco supports large forms;
  it cannot replace them. More objects can make an unresolved composition worse.
- White Space (XenderGame), observed showcase scenes ~0:43 and ~1:13: pale abstract
  floating forms and dark perspective architecture use different large silhouettes,
  coherent depth and distinct functional cues. Lesson: preserve a visual idea through
  variation; do not universally add supports or copy the palette/geometry. Static
  showcase frames cannot prove the inputs are fun or the animation is configured.
- Dream Flower (XenderGame & Knots), observed ~0:49 and ~1:47: a warm facade/ladder
  setting and a dark column/illuminated-door scene give the path a recognizable place.
  Bright landing tops and focal lighting establish hierarchy. Lesson: compose a
  place around the route rather than stamp panels, rings and loose lines uniformly.
These older showcase samples are inspiration, not a current feature certification.
Study the user's reference and song directly when available. Do not infer timing
windows or gameplay difficulty from an object dump or video spectacle alone.
)cards";
} // namespace editorai
