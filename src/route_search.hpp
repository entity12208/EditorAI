#pragma once
// Engine-independent, conservative static-cube search. These are estimates,
// never game verification. No hidden teleports or respawns are permitted.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <unordered_set>
#include <vector>

namespace editorai::route {
struct Profile {
    float speed = 311.58f, jump = 603.72f, gravity = 2799.36f;
    float half = 15.f, dt = 1.f / 240.f;
};
struct Box { float x, y, halfW, halfH; bool hazard = false, oneWay = false; };
struct Point { float x, y; };
struct Input { int tick; bool held; };
struct State {
    float y = 0.f, vy = 0.f;
    bool grounded = true, held = false;
    std::vector<Input> inputs;
};
enum class Status { Predicted, Exhausted, Budget, Invalid };
struct Result {
    Status status = Status::Invalid;
    float reachedX = 0.f;
    std::vector<Input> inputs;
    std::vector<Point> path;
    int explored = 0;
};
// Swept intervals catch hazards crossed between steps. Full rectangular
// hazard bounds intentionally err towards rejecting a potentially safe route.
inline bool advance(State& s, bool held, float x, float nextX,
                    float floor, const std::vector<Box>& boxes, const Profile& p) {
    const float oldY = s.y;
    // Windows 2.2081 native traces distinguish a fresh press from the
    // automatic jump after landing while held. The latter starts with the
    // full jump velocity; a fresh press receives this step's gravity first.
    // Omitting this difference accumulates phase error on repeated jumps.
    if (held && s.grounded) {
        s.vy = p.jump + (s.held ? p.gravity * p.dt : 0.f);
        s.grounded = false;
    }
    s.held = held;
    s.vy -= p.gravity * p.dt;
    s.y += s.vy * p.dt;
    s.grounded = false;
    if (s.y - p.half <= floor) {
        s.y = floor + p.half; s.vy = 0.f; s.grounded = true;
    }
    for (const auto& b : boxes) {
        if (nextX + p.half < b.x - b.halfW) break;
        if (x - p.half > b.x + b.halfW) continue;
        const float top = b.y + b.halfH;
        const bool horizontalAtEnd = nextX + p.half > b.x - b.halfW &&
                                     nextX - p.half < b.x + b.halfW;
        if (!b.hazard && horizontalAtEnd && s.vy <= 0.f &&
            oldY - p.half >= top - 0.01f && s.y - p.half <= top) {
            s.y = top + p.half; s.vy = 0.f; s.grounded = true;
            continue;
        }
        // A cube can leave the top of a slab. Once its trailing edge clears
        // that slab, the first falling step must not be treated as a swept
        // side collision with the support it just left. Underside/side/hazard
        // crossings remain blocked; this only admits departure from above.
        if(!b.hazard&&!horizontalAtEnd&&s.vy<=0.f&&oldY-p.half>=top-.01f&&
           x-p.half<=b.x+b.halfW&&nextX-p.half>=b.x+b.halfW)continue;
        if (b.oneWay && !b.hazard) continue;
        if (std::max(oldY, s.y) + p.half > b.y - b.halfH &&
            std::min(oldY, s.y) - p.half < top) return false;
    }
    return std::isfinite(s.y) && std::isfinite(s.vy);
}
inline Result search(const std::vector<Box>& geometry, float x0, float x1,
                     float floor, float startY, const Profile& p = {},
                     int beamWidth = 96, int maxTicks = 6000, const std::atomic_bool* cancelled = nullptr) {
    Result r; r.reachedX = x0;
    if (!std::isfinite(x0) || !std::isfinite(x1) || x1 <= x0 ||
        !std::isfinite(floor) || !std::isfinite(startY) ||
        !std::isfinite(p.speed) || !std::isfinite(p.dt) || !std::isfinite(p.jump) ||
        !std::isfinite(p.gravity) || !std::isfinite(p.half) || p.half <= 0.f ||
        p.speed <= 0.f || p.dt <= 0.f || beamWidth < 1 || maxTicks < 1) return r;
    for (const auto& box : geometry)
        if (!std::isfinite(box.x) || !std::isfinite(box.y) || !std::isfinite(box.halfW) ||
            !std::isfinite(box.halfH) || box.halfW < 0.f || box.halfH < 0.f) return r;
    std::vector<Box> sorted = geometry;
    std::sort(sorted.begin(), sorted.end(), [](const Box& a, const Box& b) {
        return a.x - a.halfW < b.x - b.halfW;
    });
    std::vector<State> beam(1);
    beam[0].y = startY;
    beam[0].grounded = std::abs(startY - floor - p.half) < 0.01f;
    float x = x0;
    size_t first = 0;
    for (int tick = 0; tick < maxTicks && x < x1; ++tick) {
        if (cancelled && cancelled->load()) { r.status = Status::Budget; return r; }
        float nextX = x + p.speed * p.dt;
        while (first < sorted.size() && sorted[first].x + sorted[first].halfW < x - p.half)
            ++first;
        std::vector<Box> active;
        for (size_t i = first; i < sorted.size() && sorted[i].x - sorted[i].halfW <= nextX + p.half; ++i)
            if (sorted[i].x + sorted[i].halfW >= x - p.half) active.push_back(sorted[i]);
        std::vector<State> next;
        std::unordered_set<int64_t> seen;
        for (const auto& prev : beam) for (bool held : {false, true}) {
            ++r.explored;
            State s = prev;
            if (!advance(s, held, x, nextX, floor, active, p)) continue;
            // Keep distinct input/ground states. This quantization is a search
            // approximation; exhausting it is not an impossibility proof.
            int64_t iy = static_cast<int64_t>(std::llround(s.y * 2.f));
            int64_t iv = static_cast<int64_t>(std::llround(s.vy / 4.f));
            int64_t key = (iy + 20000) * 100000 + (iv + 10000) * 4 +
                          (s.grounded ? 2 : 0) + (held ? 1 : 0);
            if (!seen.insert(key).second) continue;
            if (held != prev.held) s.inputs.push_back({tick, held});
            next.push_back(std::move(s));
        }
        if (next.empty()) { r.status = Status::Exhausted; return r; }
        // Prefer simpler inputs while retaining diverse trajectories.
        std::stable_sort(next.begin(), next.end(), [](const State& a, const State& b) {
            return a.inputs.size() < b.inputs.size();
        });
        if (next.size() > static_cast<size_t>(beamWidth)) next.resize(beamWidth);
        beam = std::move(next); x = nextX; r.reachedX = x;
    }
    if (x < x1) { r.status = Status::Budget; return r; }
    r.status = Status::Predicted; r.inputs = beam.front().inputs;
    // Replay the chosen sequence continuously to recover a display trace.
    State replay; replay.y = startY;
    replay.grounded = std::abs(startY - floor - p.half) < 0.01f;
    size_t input = 0; bool held = false; x = x0;
    r.path.push_back({x, replay.y});
    for (int tick = 0; x < x1 && tick < maxTicks; ++tick) {
        while (input < r.inputs.size() && r.inputs[input].tick == tick)
            held = r.inputs[input++].held;
        float nextX = x + p.speed * p.dt;
        if (!advance(replay, held, x, nextX, floor, sorted, p)) {
            r.status = Status::Exhausted; r.path.clear(); return r;
        }
        x = nextX;
        if (tick % 4 == 0) r.path.push_back({x, replay.y});
    }
    return r;
}
} // namespace editorai::route
