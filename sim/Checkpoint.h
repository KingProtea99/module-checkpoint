#pragma once

#include "mealkit/core/Math.h"
#include "mealkit/core/Reflect.h"
#include "mealkit/sim/TickTimer.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

// Checkpoints (docs/index.md): points of a level in order, how far someone got, and the way back after a fall.
// The Course is where the points are: build() makes it from the level at match start, and it is kept in the World beside the scene
// (the same on every peer, not state). A Run is the state: one per player, or one for everyone. It holds only the points' numbers,
// so the rules need no positions; where() turns a number into a place to stand when someone returns.
// Moving the player there is the game's job.
namespace checkpoint {

using mealkit::f32;
using mealkit::Quat;
using mealkit::u32;
using mealkit::u64;
using mealkit::u8;
using mealkit::Vec3;

inline constexpr u32 kMaxPoints = 64;
inline constexpr u32 kSpots = 16; // places to stand at one point
inline constexpr u32 kNone = 0xFFFFFFFFu;

// ---------------------------------------------------------------- What a designer sets

MEALKIT_STRUCT(Tuning) {
    MEALKIT_FIELD(bool, inOrder, false, "No point can be skipped");
    MEALKIT_FIELD(bool, backwards, false, "An earlier point can be taken again (you return to the one touched last)");
    MEALKIT_FIELD(mealkit::Ticks, returnDelay, mealkit::Ticks::seconds(1.0f), "From the fall to the return (s)");
    MEALKIT_FIELD(mealkit::Ticks, protection, mealkit::Ticks::seconds(1.0f), "Protected after the return (s)");
    MEALKIT_FIELD(u32, returns, 0, "Returns allowed (0: no limit)");
    MEALKIT_FIELD(bool, fallCheck, false, "Below the fall height counts as a fall");
    MEALKIT_FIELD(f32, fallHeight, -10.0f, "Fall height (m, used with the fall check)");
    MEALKIT_FIELD(bool, everyone, false, "One for everyone (under kind Match): anybody below the fall height is a fall");
};

// ---------------------------------------------------------------- The course (from the level, not state)

struct Point {
    u32 number = 0; // 0: where a run begins, 1, 2, 3 ... in the order of the course
    Vec3 position;  // where the feet go
    Quat facing;    // looks along its +z
    std::string name; // shown when it is reached and used by saves (or a strings key, may be empty)
};

struct Course {
    std::vector<Point> points; // by number; points with the same number are alternatives, in the order they were given
    u32 last = 0;              // the number of the last point (0: there are none)
};

// Sorts the points of a level and checks them, at match start. Two points may share a number: either one counts, and the way back
// leads to the one that was touched. false (errors say why) leaves the course empty. No points at all is a level without checkpoints.
inline bool build(Course& course, std::vector<Point> points, std::vector<std::string>& errors) {
    course = {};
    const size_t before = errors.size();
    const auto called = [](const Point& p) { return "checkpoint " + std::to_string(p.number) + (p.name.empty() ? "" : " '" + p.name + "'"); };
    if (points.size() > kMaxPoints) errors.push_back("checkpoints: " + std::to_string(points.size()) + " points, at most " + std::to_string(kMaxPoints));
    std::stable_sort(points.begin(), points.end(), [](const Point& a, const Point& b) { return a.number < b.number; });
    u32 last = 0;
    for (size_t i = 0; i < points.size(); ++i) {
        Point& p = points[i];
        if (p.number - last > 1) errors.push_back(called(p) + ": there is no checkpoint " + std::to_string(last + 1) + " before it");
        last = p.number;
        // x - x is 0 for every number that is one
        const f32 sum = (p.position.x - p.position.x) + (p.position.y - p.position.y) + (p.position.z - p.position.z);
        if (!(sum == 0.0f)) errors.push_back(called(p) + ": its position is not a number");
        p.facing = mealkit::normalize(p.facing);
        if (!(p.facing.w - p.facing.w == 0.0f)) errors.push_back(called(p) + ": its rotation is not a number");
        for (size_t other = 0; other < i && !p.name.empty(); ++other)
            if (points[other].name == p.name && points[other].number != p.number)
                errors.push_back(called(p) + ": checkpoint " + std::to_string(points[other].number) + " has this name too");
    }
    if (errors.size() != before) return false;
    course.points = std::move(points);
    course.last = last;
    return true;
}

// ---------------------------------------------------------------- State

// Returning: fell, and waits for the return. Out: fell once more than returns are allowed.
MEALKIT_ENUM(Status, u8, Running, Returning, Out)

MEALKIT_STRUCT(Run) {
    MEALKIT_FIELD(u32, last, 0, "Number of the course's last point (0: no course)");
    MEALKIT_FIELD(u32, furthest, 0, "Furthest point reached (0: none yet)");
    MEALKIT_FIELD(u32, at, 0, "Returns to this point (0: the start)");
    MEALKIT_FIELD(u32, which, kNone, "Which of the points with that number (place in the course, from follow with a position)");
    MEALKIT_FIELD(u32, reachedTick, 0, "Reached it at (tick)");
    MEALKIT_FIELD(u32, falls, 0, "Falls");
    MEALKIT_FIELD(u32, allowed, 0, "Returns allowed (0: no limit; from the settings, for the view)");
    MEALKIT_FIELD(Status, status, Status::Running, "Status");
    MEALKIT_FIELD(mealkit::sim::TickTimer, returnAt, {}, "Returns at");
    MEALKIT_FIELD(mealkit::sim::TickTimer, protection, {}, "Protected until (0: not protected)");
};

// ---------------------------------------------------------------- Questions

inline bool finished(const Run& run) { return run.last > 0 && run.furthest == run.last; }
inline bool isProtected(const Run& run, u32 tick) { return !run.protection.ready(tick); }
// 0 at the start, 1 at the last point
inline f32 progress(const Run& run) { return run.last ? static_cast<f32>(run.furthest) / static_cast<f32>(run.last) : 0.0f; }
// Ticks until the return (0 when nobody waits for one)
inline u32 remaining(const Run& run, u32 tick) { return run.status == Status::Returning ? run.returnAt.remaining(tick) : 0u; }
inline u32 returnsLeft(const Run& run) { return run.falls < run.allowed ? run.allowed - run.falls : 0u; } // only with a limit
inline bool fallen(const Tuning& t, Vec3 position) { return t.fallCheck && position.y < t.fallHeight; }

// ---------------------------------------------------------------- Rules

enum class Reached : u8 { No, First, Again };
enum class Fell : u8 { No, Returning, Out };

namespace detail {

inline u32 later(u32 tick, u32 ticks) { return ticks > 0xFFFFFFFFu - tick ? 0xFFFFFFFFu : tick + ticks; }

// The place in the course of the point with this number that is nearest to `from`, the first when it doesn't matter
inline u32 nearest(const Course& course, u32 number, Vec3 from) {
    u32 best = kNone;
    for (u32 i = 0; i < course.points.size(); ++i) {
        if (course.points[i].number != number) continue;
        if (best == kNone || mealkit::lengthSq(course.points[i].position - from) < mealkit::lengthSq(course.points[best].position - from)) best = i;
    }
    return best;
}

inline void putBack(Run& run, const Tuning& t, u32 tick) {
    run.status = Status::Running;
    run.returnAt = {};
    run.protection = {};
    if (t.protection.value) run.protection.readyTick = later(tick, t.protection.value);
}

} // namespace detail

// Tells a run which course it is on: once after build(), or before every step (nothing changes then). A run that was further
// than a shorter course goes is at its last point.
inline void follow(Run& run, const Course& course) {
    run.last = course.last;
    run.furthest = std::min(run.furthest, run.last);
    if (run.at <= run.last) return;
    run.at = run.last;
    run.which = kNone;
}

// The same, with where the player is now: after a point was reached this remembers which one it was, when several have the number.
// Call it every tick with the position, before the points are looked at.
inline void follow(Run& run, const Course& course, Vec3 position) {
    follow(run, course);
    if (run.which >= course.points.size() || course.points[run.which].number != run.at) run.which = detail::nearest(course, run.at, position);
}

// From the start again: no point reached, no falls. The course stays.
inline void reset(Run& run) {
    const u32 last = run.last;
    run = {};
    run.last = last;
}

// Someone is at the point with this number. First: further than ever. Again: an earlier point, with `backwards`.
// Standing at the point one returns to anyway is No, so it can be called every tick.
inline Reached reach(Run& run, const Tuning& t, u32 number, u32 tick) {
    if (number == 0 || number > run.last || number == run.at || run.status == Status::Out) return Reached::No;
    const bool first = number > run.furthest;
    if (first ? t.inOrder && number != run.furthest + 1 : !t.backwards) return Reached::No;
    if (first) run.furthest = number;
    run.at = number;
    run.which = kNone;
    run.reachedTick = tick;
    return first ? Reached::First : Reached::Again;
}

// Brings a run up to a point someone else reached (a teammate, or the others for a player who joins late), whatever it skips
inline bool give(Run& run, u32 number, u32 tick) {
    if (number > run.last || number <= run.furthest || run.status == Status::Out) return false;
    run.furthest = run.at = number;
    run.which = kNone;
    run.reachedTick = tick;
    return true;
}

// Fell or died: the return comes after the delay, from step(). Out when no return is left. No while one is on the way.
inline Fell fall(Run& run, const Tuning& t, u32 tick) {
    if (run.status != Status::Running) return Fell::No;
    if (run.falls != 0xFFFFFFFFu) ++run.falls;
    run.allowed = t.returns;
    run.protection = {};
    if (t.returns && run.falls > t.returns) {
        run.status = Status::Out;
        return Fell::Out;
    }
    run.status = Status::Returning;
    run.returnAt.readyTick = detail::later(tick, t.returnDelay.value);
    return Fell::Returning;
}

// Returns at once: ends the wait after a fall, or puts back someone who is stuck. That is no fall and costs no return.
inline bool back(Run& run, const Tuning& t, u32 tick) {
    if (run.status == Status::Out) return false;
    detail::putBack(run, t, tick);
    return true;
}

// Once per tick. true: the wait is over, put the player where where() says in this tick.
inline bool step(Run& run, const Tuning& t, u32 tick) {
    run.allowed = t.returns;
    if (run.protection.ready(tick)) run.protection = {};
    if (run.status != Status::Returning || !run.returnAt.ready(tick)) return false;
    detail::putBack(run, t, tick);
    return true;
}

// ---------------------------------------------------------------- Places

struct Place {
    bool found = false; // false: the course has no point for it (no start, number 0): use the game's own spawn
    Vec3 position;
    Quat facing;
};

// Where the run returns to. `who` is the player's slot: up to kSpots players at one point stand `spacing` meters apart, beside and
// behind each other. `from` is where the player is now: it decides between points with the same number when follow() was never told
// a position (a run everyone shares).
inline Place where(const Course& course, const Run& run, u32 who, Vec3 from, f32 spacing = 1.5f) { // const-ok: default distance
    const bool known = run.which < course.points.size() && course.points[run.which].number == run.at;
    const u32 index = known ? run.which : detail::nearest(course, run.at, from);
    if (index == kNone) return {};
    const Point& point = course.points[index];
    // {to the right, behind}, nearest first
    static constexpr mealkit::i32 kSpot[kSpots][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {1, 1}, {-1, 1}, {2, 0}, {-2, 0},
                                                     {2, 1}, {-2, 1}, {0, 2}, {1, 2}, {-1, 2}, {2, 2}, {-2, 2}, {0, 3}};
    Vec3 ahead = mealkit::rotate(point.facing, {0.0f, 0.0f, 1.0f});
    ahead.y = 0.0f; // a tilted point still has level ground around it
    ahead = mealkit::normalize(ahead);
    if (mealkit::lengthSq(ahead) == 0.0f) ahead = {0.0f, 0.0f, 1.0f};
    const Vec3 right{ahead.z, 0.0f, -ahead.x};
    const f32 apart = spacing > 0.0f ? spacing : 0.0f;
    const mealkit::i32* spot = kSpot[who % kSpots];
    return {true, point.position + right * (static_cast<f32>(spot[0]) * apart) - ahead * (static_cast<f32>(spot[1]) * apart), point.facing};
}

// The number of the nearest point within `radius` (0: none), for games without trigger zones: reach(run, t, nearby(...), tick)
inline u32 nearby(const Course& course, Vec3 position, f32 radius) {
    u32 number = 0;
    f32 best = radius > 0.0f ? radius * radius : -1.0f;
    for (const Point& p : course.points) {
        const f32 distance = mealkit::lengthSq(p.position - position);
        if (p.number == 0 || !(distance <= best) || (number && distance == best)) continue;
        best = distance;
        number = p.number;
    }
    return number;
}

} // namespace checkpoint
