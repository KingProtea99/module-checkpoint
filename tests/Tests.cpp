// Checkpoint module tests: the course and its problems, order, falls and returns to the tick, protection, limits, places to stand, saving,
// snapshots, the registered system in a composition with flow rows, the view's values, the module's own files.
#include "checkpoint/sim/Checkpoint.h"
#include "checkpoint/sim/CheckpointSave.h"
#include "checkpoint/sim/CheckpointSystem.h"
#include "checkpoint/view/CheckpointView.h"

#include "mealkit/core/Composition.h"
#include "mealkit/core/DetMath.h"
#include "mealkit/core/Hash.h"
#include "mealkit/core/Random.h"
#include "mealkit/sim/Table.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

static int g_failed = 0;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::printf("%s(%d): FAIL %s\n", __FILE__, __LINE__, #x);                                                  \
            ++g_failed;                                                                                                \
        }                                                                                                              \
    } while (0)

using namespace checkpoint;
namespace sys = mealkit::systems;

static_assert(std::is_trivially_copyable_v<Run> && !mealkit::reflect::hasStringField<Run>() && !mealkit::reflect::hasStringField<Saved>());

static constexpr u32 kEnd = 0xFFFFFFFFu;
static const f32 kNan = std::numeric_limits<f32>::quiet_NaN();
static const f32 kInf = std::numeric_limits<f32>::infinity();

static Point point(u32 number, Vec3 position, const char* name = "") {
    Point p;
    p.number = number;
    p.position = position;
    p.name = name;
    return p;
}

// A start and points 1 to count, 10 m apart along x
static Course straight(u32 count) {
    std::vector<Point> points;
    for (u32 n = 0; n <= count; ++n) points.push_back(point(n, {static_cast<f32>(n) * 10.0f, 0, 0}));
    Course course;
    std::vector<std::string> errors;
    CHECK(build(course, points, errors) && errors.empty());
    return course;
}

static Tuning tuned(u32 delay, u32 protection, u32 returns = 0) {
    Tuning t;
    t.returnDelay.value = delay;
    t.protection.value = protection;
    t.returns = returns;
    return t;
}

static u64 hashOf(const Run& run) { return mealkit::reflect::hashOf(run); }
static bool same(Vec3 a, Vec3 b) { return mealkit::length(a - b) < 1e-4f; }
static bool has(const std::vector<std::string>& errors, const char* text) { return std::find(errors.begin(), errors.end(), text) != errors.end(); }

static void courses() {
    Course course;
    std::vector<std::string> errors;
    // Any order in the level; the same number twice keeps the order they were placed in
    CHECK(build(course, {point(2, {20, 0, 0}, "bridge"), point(0, {}), point(1, {10, 0, 0}), point(2, {20, 0, 9}, "tunnel"), point(3, {30, 0, 0})}, errors));
    CHECK(errors.empty() && course.last == 3 && course.points.size() == 5);
    CHECK(course.points[0].number == 0 && course.points[1].number == 1 && course.points[2].name == "bridge" && course.points[3].name == "tunnel");

    // No points is a level without checkpoints; a start alone has nothing to reach
    CHECK(build(course, {}, errors) && course.last == 0 && course.points.empty());
    CHECK(build(course, {point(0, {})}, errors) && course.last == 0 && course.points.size() == 1);

    // Everything wrong is named at once, and nothing is left of the course
    Point spun = point(1, {});
    spun.facing.y = kNan;
    CHECK(!build(course, {spun, point(3, {0, kNan, 0}, "tower"), point(4, {kInf, 0, 0}), point(6, {}, "tower")}, errors));
    CHECK(course.points.empty() && course.last == 0 && errors.size() == 6);
    CHECK(has(errors, "checkpoint 1: its rotation is not a number"));
    CHECK(has(errors, "checkpoint 3 'tower': there is no checkpoint 2 before it"));
    CHECK(has(errors, "checkpoint 3 'tower': its position is not a number"));
    CHECK(has(errors, "checkpoint 4: its position is not a number"));
    CHECK(has(errors, "checkpoint 6 'tower': there is no checkpoint 5 before it"));
    CHECK(has(errors, "checkpoint 6 'tower': checkpoint 3 has this name too"));

    errors.clear();
    CHECK(!build(course, {point(2, {})}, errors) && errors.size() == 1 && errors[0] == "checkpoint 2: there is no checkpoint 1 before it");
    errors.clear();
    CHECK(!build(course, {point(kEnd, {}), point(1, {}), point(kEnd, {})}, errors) && errors.size() == 1 && errors[0] == "checkpoint 4294967295: there is no checkpoint 2 before it");
    // Alternatives may share a name; a rotation without a length looks ahead
    errors.clear();
    Point flat = point(1, {}, "gate");
    flat.facing = {0, 0, 0, 0};
    CHECK(build(course, {flat, point(1, {}, "gate")}, errors) && course.points[0].facing.w == 1.0f);

    std::vector<Point> doors; // many alternatives stay in the order they were placed
    for (u32 i = 0; i < 40; ++i) doors.push_back(point(i % 2 + 1, {static_cast<f32>(i), 0, 0}));
    CHECK(build(course, doors, errors) && course.last == 2);
    for (u32 i = 0; i < 20; ++i) CHECK(course.points[i].position.x == static_cast<f32>(i * 2) && course.points[20 + i].position.x == static_cast<f32>(i * 2 + 1));

    std::vector<Point> many;
    for (u32 n = 1; n <= kMaxPoints; ++n) many.push_back(point(n, {}));
    CHECK(build(course, many, errors) && course.last == kMaxPoints);
    many.push_back(point(kMaxPoints, {}));
    CHECK(!build(course, many, errors) && has(errors, "checkpoints: 65 points, at most 64") && course.last == 0);
}

static void reaching() {
    const Course course = straight(5);
    Tuning t = tuned(30, 30);
    Run run;
    CHECK(reach(run, t, 1, 1) == Reached::No); // no course yet
    follow(run, course);
    CHECK(run.last == 5 && progress(run) == 0.0f && !finished(run));

    CHECK(reach(run, t, 1, 7) == Reached::First && run.furthest == 1 && run.at == 1 && run.reachedTick == 7);
    CHECK(reach(run, t, 1, 8) == Reached::No && run.reachedTick == 7); // standing on it
    CHECK(reach(run, t, 0, 8) == Reached::No && reach(run, t, 6, 8) == Reached::No && reach(run, t, kEnd, 8) == Reached::No);
    CHECK(reach(run, t, 3, 9) == Reached::First && run.at == 3 && progress(run) == 0.6f); // skipping is allowed
    CHECK(reach(run, t, 2, 10) == Reached::No && run.at == 3);

    t.backwards = true;
    CHECK(reach(run, t, 2, 11) == Reached::Again && run.at == 2 && run.furthest == 3 && run.reachedTick == 11 && progress(run) == 0.6f);
    CHECK(reach(run, t, 3, 12) == Reached::Again && run.at == 3);

    t.inOrder = true;
    CHECK(reach(run, t, 5, 13) == Reached::No && run.furthest == 3);
    CHECK(reach(run, t, 4, 13) == Reached::First && !finished(run));
    CHECK(reach(run, t, 5, 14) == Reached::First && finished(run) && progress(run) == 1.0f);
    CHECK(reach(run, t, 5, 15) == Reached::No);

    // From someone else: forward only, whatever it skips
    Run late;
    CHECK(!give(late, 1, 20));
    follow(late, course);
    CHECK(give(late, 4, 20) && late.furthest == 4 && late.at == 4 && late.reachedTick == 20);
    CHECK(!give(late, 4, 21) && !give(late, 2, 21) && !give(late, 6, 21) && !give(late, 0, 21) && late.reachedTick == 20);

    // A shorter course (edited level) brings the run in range, a longer one leaves it
    follow(late, straight(2));
    CHECK(late.last == 2 && late.furthest == 2 && late.at == 2 && finished(late));
    follow(late, straight(8));
    CHECK(late.last == 8 && late.furthest == 2 && !finished(late));
    follow(late, Course{});
    CHECK(late.last == 0 && late.at == 0 && progress(late) == 0.0f && !finished(late));
}

static void falling() {
    const Course course = straight(4);
    const Tuning t = tuned(30, 20, 2);
    Run run;
    follow(run, course);
    reach(run, t, 2, 5);

    CHECK(!step(run, t, 99) && remaining(run, 99) == 0);
    CHECK(fall(run, t, 100) == Fell::Returning && run.falls == 1 && remaining(run, 100) == 30 && returnsLeft(run) == 1);
    CHECK(fall(run, t, 101) == Fell::No && run.falls == 1); // one fall, however often it is reported
    CHECK(!step(run, t, 129) && remaining(run, 129) == 1);
    CHECK(step(run, t, 130) && run.status == Status::Running && run.at == 2 && !step(run, t, 131));
    CHECK(isProtected(run, 130) && isProtected(run, 149) && !isProtected(run, 150));
    CHECK(!step(run, t, 149) && run.protection.readyTick == 150);
    CHECK(!step(run, t, 150) && run.protection.readyTick == 0);

    // A teammate's point counts while waiting for the return
    fall(run, t, 200);
    CHECK(give(run, 3, 210) && run.status == Status::Returning && step(run, t, 230) && run.at == 3);

    // A fall ends the protection. The third one is one too many: nothing but reset() goes on
    CHECK(isProtected(run, 231) && fall(run, t, 231) == Fell::Out && run.status == Status::Out && run.falls == 3 && !isProtected(run, 231));
    CHECK(returnsLeft(run) == 0 && remaining(run, 231) == 0);
    CHECK(!step(run, t, 1000) && !back(run, t, 1000) && fall(run, t, 1000) == Fell::No && reach(run, t, 4, 1000) == Reached::No && !give(run, 4, 1000));
    reset(run);
    CHECK(run.status == Status::Running && run.falls == 0 && run.furthest == 0 && run.at == 0 && run.last == 4 && run.reachedTick == 0);

    // At once: ends the wait, or puts back someone who is stuck, without a fall
    fall(run, t, 300);
    CHECK(back(run, t, 301) && run.status == Status::Running && run.falls == 1 && isProtected(run, 320) && !isProtected(run, 321) && !step(run, t, 330));
    CHECK(back(run, t, 340) && run.falls == 1);

    // No wait, no protection: the return is in the next step, also in the same tick and at tick 0
    const Tuning quick = tuned(0, 0);
    Run now;
    CHECK(fall(now, quick, 0) == Fell::Returning && step(now, quick, 0) && !isProtected(now, 0) && now.falls == 1);
    Run early;
    CHECK(fall(early, t, 0) == Fell::Returning && !step(early, t, 29) && step(early, t, 30));

    // Numbers at their limits: a tick past the end stays at the end instead of starting over, falls stop counting
    const Tuning slow = tuned(kEnd, kEnd);
    Run old;
    old.falls = kEnd;
    CHECK(fall(old, slow, 1000) == Fell::Returning && old.falls == kEnd && old.returnAt.readyTick == kEnd && !step(old, slow, kEnd - 1) && step(old, slow, kEnd));
    CHECK(old.protection.readyTick == kEnd);
    CHECK(fall(old, tuned(1, 1, kEnd), kEnd) == Fell::Returning); // kEnd falls are not more than kEnd returns

    // The fall height: off by default, exact, and 0 is a height like any other
    Tuning height;
    CHECK(!fallen(height, {0, -1e9f, 0}));
    height.fallCheck = true;
    height.fallHeight = 0.0f;
    CHECK(fallen(height, {0, -0.01f, 0}) && !fallen(height, {0, 0, 0}) && !fallen(height, {0, kNan, 0}));
}

static void places() {
    Course course;
    std::vector<std::string> errors;
    Point start = point(0, {1, 2, 3});
    start.facing = mealkit::detYawQuat(mealkit::kDetHalfPi); // looks along +x
    Point tilted = point(3, {0, 0, 50});
    tilted.facing = mealkit::detQuatFromAxisAngle({1, 0, 0}, 0.5f);
    Point down = point(4, {0, 0, 60});
    down.facing = mealkit::detQuatFromAxisAngle({1, 0, 0}, mealkit::kDetHalfPi);
    CHECK(build(course, {start, point(1, {10, 0, 0}), point(2, {20, 0, 0}, "left"), point(2, {20, 0, 30}, "right"), tilted, down}, errors));
    Run run;
    follow(run, course);

    // The start faces +x: right is -z, behind is -x
    Place p = where(course, run, 0, {});
    CHECK(p.found && same(p.position, {1, 2, 3}) && same(mealkit::rotate(p.facing, {0, 0, 1}), {1, 0, 0}));
    CHECK(same(where(course, run, 1, {}, 2.0f).position, {1, 2, 1}) && same(where(course, run, 2, {}, 2.0f).position, {1, 2, 5}));
    CHECK(same(where(course, run, 3, {}, 2.0f).position, {-1, 2, 3}) && same(where(course, run, kSpots, {}, 2.0f).position, {1, 2, 3}));

    // Of points with the same number the one that was touched, wherever the player is by then
    Run touched = run;
    const Tuning t = tuned(1, 1);
    follow(touched, course, {10, 0, 0});
    reach(touched, t, 1, 1);
    follow(touched, course, {10, 0, 0});
    CHECK(reach(touched, t, 2, 2) == Reached::First && touched.which == kNone);
    follow(touched, course, {20, 0, 29});
    CHECK(touched.which == 3);
    follow(touched, course, {20, -30, 0});
    CHECK(touched.which == 3 && same(where(course, touched, 0, {20, -30, 0}).position, {20, 0, 30}));
    CHECK(give(touched, 3, 3) && touched.which == kNone && same(where(course, touched, 0, {}).position, {0, 0, 50}));
    touched.which = 1; // of another number (the level changed): not used
    CHECK(same(where(course, touched, 0, {}).position, {0, 0, 50}));
    follow(touched, course, {});
    CHECK(touched.which == 4);

    // Without a position from follow() the nearer one now, the first when it doesn't matter
    give(run, 2, 1);
    CHECK(same(where(course, run, 0, {25, -20, 26}).position, {20, 0, 30}) && same(where(course, run, 0, {25, -20, 2}).position, {20, 0, 0}));
    CHECK(same(where(course, run, 0, {20, 0, 15}).position, {20, 0, 0}) && same(where(course, run, 0, {kNan, 0, 30}).position, {20, 0, 0}));

    // Everyone gets a spot of their own, at the default distance, on level ground
    for (const u32 number : {3u, 4u}) {
        give(run, number, 1);
        std::vector<Vec3> spots;
        for (u32 who = 0; who < kSpots; ++who) {
            spots.push_back(where(course, run, who, {}).position);
            CHECK(spots.back().y == 0.0f);
            for (u32 other = 0; other < who; ++other) CHECK(mealkit::length(spots[who] - spots[other]) > 1.49f);
        }
    }
    // A distance that is none puts them on the point itself
    CHECK(same(where(course, run, 5, {}, 0.0f).position, {0, 0, 60}) && same(where(course, run, 5, {}, -3.0f).position, {0, 0, 60}));
    CHECK(same(where(course, run, 5, {}, kNan).position, {0, 0, 60}));

    // No start in the level: the game's own spawn
    Course bare;
    CHECK(build(bare, {point(1, {})}, errors));
    Run fresh;
    follow(fresh, bare);
    CHECK(!where(bare, fresh, 0, {}).found && !where(Course{}, fresh, 0, {}).found);
    give(fresh, 1, 1);
    CHECK(where(bare, fresh, 0, {}).found);

    // Points by distance: the edge is inside, the nearest counts, the start never does
    CHECK(nearby(course, {12, 0, 0}, 2.0f) == 1 && nearby(course, {12.1f, 0, 0}, 2.0f) == 0 && nearby(course, {16, 0, 0}, 20.0f) == 2);
    CHECK(nearby(course, {1, 2, 3}, 1.0f) == 0 && nearby(course, {15, 0, 0}, 10.0f) == 1);
    CHECK(nearby(course, {10, 0, 0}, 0.0f) == 0 && nearby(course, {10, 0, 0}, -5.0f) == 0 && nearby(course, {10, 0, 0}, kNan) == 0);
    CHECK(nearby(course, {kNan, 0, 0}, 5.0f) == 0 && nearby(course, {0, 0, 61}, kInf) == 4);
}

static void saving() {
    Course course;
    std::vector<std::string> errors;
    CHECK(build(course, {point(1, {}, "mill"), point(2, {}, "bridge"), point(2, {}, "tunnel"), point(3, {})}, errors));
    Run run;
    follow(run, course);
    CHECK(save(run, course).number == 0 && save(run, course).key == 0);
    give(run, 2, 50);
    fall(run, tuned(5, 5), 60);
    const Saved named = save(run, course);
    CHECK(named.number == 2 && named.key == mealkit::fnv1a("bridge"));
    give(run, 3, 61);
    const Saved numbered = save(run, course);
    CHECK(numbered.number == 3 && numbered.key == 0);

    // The next version of the game has another point in front, and lost its last one
    Course next;
    CHECK(build(next, {point(1, {}, "camp"), point(2, {}, "mill"), point(3, {}, "bridge")}, errors));
    Run loaded;
    loaded.falls = 9;
    CHECK(load(loaded, next, named) && loaded.furthest == 3 && loaded.at == 3 && loaded.last == 3 && loaded.falls == 0 && loaded.reachedTick == 0);
    CHECK(load(loaded, course, numbered) && loaded.at == 3);
    CHECK(load(loaded, straight(1), numbered) && loaded.at == 1); // by number, as far as the course goes
    CHECK(!load(loaded, straight(5), named) && loaded.at == 0 && loaded.last == 5); // the name is gone
    CHECK(!load(loaded, course, Saved{}) && loaded.at == 0 && !load(loaded, Course{}, numbered));
}

// The same calls give the same state on every machine, and a copy goes on like the original
static void determinism() {
    const Course course = straight(10);
    Tuning t = tuned(12, 7);
    t.backwards = true;
    const auto play = [&](Run& run, mealkit::Pcg32& random, u32 from, u32 to) {
        for (u32 tick = from; tick < to; ++tick) {
            follow(run, course);
            const u32 dice = random.next() % 40;
            if (dice < 11) reach(run, t, dice, tick);
            if (dice == 20) fall(run, t, tick);
            if (dice == 21) back(run, t, tick);
            if (dice == 22) give(run, run.furthest + 1, tick);
            step(run, t, tick);
        }
    };
    Run a, b, c;
    mealkit::Pcg32 ra(7), rb(7), rc(8);
    play(a, ra, 0, 600);
    play(b, rb, 0, 250);
    Run copy = b; // a snapshot in the middle
    mealkit::Pcg32 again = rb;
    play(b, rb, 250, 600);
    play(copy, again, 250, 600);
    play(c, rc, 0, 600);
    CHECK(hashOf(a) == hashOf(b) && hashOf(a) == hashOf(copy) && hashOf(a) != hashOf(c));
    CHECK(a.falls > 5 && a.furthest == 10);
    Run changed = a;
    ++changed.falls;
    CHECK(hashOf(changed) != hashOf(a));
}

// ---------------------------------------------------------------- The system as a game runs it

// Stands in for objects.trigger of the objects module: a ball around a point that says who came in
MEALKIT_STRUCT(Ball) {
    MEALKIT_FIELD(Vec3, center, {}, "Center");
    MEALKIT_FIELD(u32, inside, 0, "Who is inside (bits)");
};
static void stepBalls(sys::Context& c, sys::Components<Ball> all) {
    all.forEach([&](Ball& ball, u32 zone) {
        u32 now = 0;
        for (u32 i = 0; i < c.pointCount; ++i)
            if (mealkit::lengthSq(c.points[i] - ball.center) <= 4.0f) now |= 1u << c.pointSlots[i];
        for (u32 who = 0; who < 32; ++who)
            if ((now & ~ball.inside) >> who & 1u) c.emit(0, zone, who);
        ball.inside = now;
    });
}
MEALKIT_SYSTEM(ball, "test.trigger") {
    system.component<Ball>();
    system.events = {"enter"};
    system.onStep<Ball, &stepBalls>();
}

// Stands in for health: died and revived, and what it lets through
MEALKIT_STRUCT(Body) {
    MEALKIT_FIELD(bool, dead, false, "Dead");
    MEALKIT_FIELD(f32, damageTaken, 1.0f, "Damage taken");
    MEALKIT_FIELD(f32, got, 0.0f, "Last amount");
};
static bool actBody(sys::Context& c, Body& b, u32 slot, u32 action, f32 amount) {
    b.dead = action == 0;
    b.got = amount;
    if (b.dead) c.emit(0, slot);
    return true;
}
static void feedBody(Body& b, u32, f32 value) { b.damageTaken = value; }
MEALKIT_SYSTEM(body, "test.health") {
    system.component<Body>();
    system.events = {"died"};
    system.actions = {"kill", "revive"};
    system.inputs = {"damageTaken"};
    system.onAct<Body, &actBody>();
    system.onInput<Body, &feedBody>();
}

struct PawnId {
    u32 slot, generation;
};

// A small game: a course of 4 points, pawns that stand where the test puts them, zones on the points
struct Game {
    sys::Runner runner;
    sys::ComponentStore parts;
    Course course = straight(4);
    std::vector<Vec3> pawns;
    std::string kind = "Pawn"; // whose returns move them
    u32 tick = 0;

    bool start(const char* compose, const std::vector<sys::FlowRow>& rows) {
        sys::Composition composition;
        std::vector<std::string> errors;
        mealkit::sim::Table<sys::FlowRow> flow;
        for (const sys::FlowRow& row : rows) {
            flow.ids.push_back("row" + std::to_string(flow.ids.size()));
            flow.rows.push_back(row);
        }
        const bool ok = sys::parseComposition(compose, "game.compose", composition, errors) && runner.setup(composition, {"Pawn", "Zone"}, parts, errors) && runner.setFlow(flow, errors);
        for (const std::string& e : errors) std::printf("%s\n", e.c_str());
        runner.place(parts, "Match", 0, 0);
        for (u32 n = 1; n <= course.last; ++n) {
            Ball zone;
            zone.center = course.points[n].position;
            runner.place(parts, "Zone", n - 1, "test.trigger", zone, 0);
            runner.tag("Zone", n - 1, "cp_" + std::to_string(n));
        }
        return ok;
    }
    void join(Vec3 position) {
        pawns.push_back(position);
        runner.place(parts, "Pawn", static_cast<u32>(pawns.size()) - 1, tick);
    }
    void step() {
        ++tick;
        runner.clearEvents();
        std::vector<u32> slots;
        for (u32 i = 0; i < pawns.size(); ++i) slots.push_back(i);
        if (kind == "Match") follow(parts, course);
        else follow(parts, kind.c_str(), slots.data(), pawns.data(), static_cast<u32>(slots.size()), course);
        runner.setVisitors("Pawn", slots.data(), pawns.data(), static_cast<u32>(slots.size()));
        runner.step(parts, tick);
        forEachReturned(runner, parts, kind.c_str(), [&](u32 slot, const Run& run) {
            for (u32 i = 0; i < pawns.size(); ++i)
                if (kind == "Match" || i == slot) pawns[i] = where(course, run, i, pawns[i]).position;
        });
    }
    void steps(u32 count) {
        for (u32 i = 0; i < count; ++i) step();
    }
    const Run& run(u32 slot) const { return *runOf(parts, kind.c_str(), slot); }
    bool act(u32 slot, const char* action, f32 amount) { return runner.act(parts, "Pawn", PawnId{slot, 1}, "checkpoint", action, amount, tick); }
    // Events of the checkpoint system in this tick, as "slot:event=value"
    std::string said() const {
        std::string text;
        for (const auto& fired : runner.events()) {
            if (std::strcmp(fired.system->name, "checkpoint") != 0) continue;
            text += (text.empty() ? "" : " ") + std::to_string(fired.event.slot) + ":" + fired.system->events[fired.event.event] + "=" + std::to_string(static_cast<int>(fired.event.value));
        }
        return text;
    }
};

static sys::FlowRow row(const char* when, const char* from, const char* run, sys::FlowTarget target, f32 amount = 1.0f) {
    sys::FlowRow r;
    r.when = when, r.from = from, r.run = run, r.target = target, r.amount = amount;
    return r;
}

// The rows of docs/index.md: a row a point, dying is a fall, the return heals, protection reaches health by a wire
static void composedEach() {
    Game game;
    const char* compose = "@format compose 1\n"
                          "kind Pawn\n"
                          "  use checkpoint\n"
                          "    returnDelay 1\n"
                          "    protection 2\n"
                          "    returns 3\n"
                          "    fallCheck true\n"
                          "    fallHeight -5\n"
                          "  use test.health\n"
                          "    damageTaken @checkpoint.damageTaken\n"
                          "kind Zone\n"
                          "  use test.trigger\n"
                          "order\n  test.trigger\n  checkpoint\n  test.health\n  flow\n";
    std::vector<sys::FlowRow> rows;
    const std::string names[] = {"cp_1", "cp_2", "cp_3", "cp_4"};
    for (u32 n = 1; n <= 4; ++n) rows.push_back(row("test.trigger.enter", names[n - 1].c_str(), "checkpoint.reach", sys::FlowTarget::Other, static_cast<f32>(n)));
    rows.push_back(row("test.health.died", "", "checkpoint.fall", sys::FlowTarget::Self));
    rows.push_back(row("checkpoint.returned", "", "test.health.revive", sys::FlowTarget::Self, 40));
    CHECK(game.start(compose, rows));
    const u32 rate = mealkit::reflect::tickRate();
    game.join({0, 0, 0});
    game.join({0, 0, 1});
    CHECK(!game.act(0, "reach", 1)); // the course is not known before the first tick
    CHECK(game.run(0).allowed == 3);
    game.step();
    CHECK(game.said().empty());

    game.pawns[1] = {20, 0, 0};
    game.step();
    CHECK(game.said() == "1:reached=2" && game.run(1).at == 2 && game.run(1).reachedTick == game.tick && game.run(0).furthest == 0);
    CHECK(game.parts.value("Pawn", 1, "courseProgress", -1) == 0.5f && game.parts.value("Pawn", 0, "courseProgress", -1) == 0.0f);

    // Falls below the height, returns to the tick, to a spot of its own, protected
    game.pawns[1] = {25, -5.1f, 0};
    game.step();
    const u32 fell = game.tick;
    CHECK(game.said() == "1:fell=1" && game.parts.value("Pawn", 1, "damageTaken", -1) == 1.0f);
    game.steps(rate - 1);
    CHECK(game.said().empty() && game.run(1).status == Status::Returning && game.run(1).falls == 1);
    game.step();
    CHECK(game.tick == fell + rate && game.said() == "1:returned=1" && same(game.pawns[1], {21.5f, 0, 0}));
    CHECK(game.parts.find<Body>("Pawn", 1, "test.health")->got == 40.0f && game.parts.find<Body>("Pawn", 1, "test.health")->damageTaken == 0.0f);
    game.steps(2 * rate - 1);
    CHECK(game.run(1).falls == 1 && game.parts.value("Pawn", 1, "damageTaken", -1) == 0.0f);
    game.step();
    CHECK(game.parts.value("Pawn", 1, "damageTaken", -1) == 1.0f && game.parts.find<Body>("Pawn", 1, "test.health")->damageTaken == 1.0f);

    // Dying is a fall too, handled by the row in the same tick
    CHECK(game.runner.act(game.parts, "Pawn", PawnId{0, 1}, "test.health", "kill", 1, game.tick) && game.parts.find<Body>("Pawn", 0, "test.health")->dead);
    game.runner.step(game.parts, game.tick);
    CHECK(game.run(0).status == Status::Returning && game.said() == "0:fell=1");
    game.steps(rate);
    CHECK(game.said() == "0:returned=1" && same(game.pawns[0], {0, 0, 0}) && !game.parts.find<Body>("Pawn", 0, "test.health")->dead); // to the start

    // The last point; returns run out
    game.pawns[1] = {40, 0, 0};
    game.step();
    CHECK(game.said() == "1:reached=4 1:finished=1" && game.parts.value("Pawn", 1, "courseProgress", -1) == 1.0f);
    CHECK(game.act(1, "fall", 1) && game.act(1, "back", 1) && game.act(1, "fall", 1) && game.act(1, "back", 1) && game.run(1).falls == 3);
    game.runner.clearEvents();
    CHECK(game.act(1, "fall", 1) && game.said() == "1:fell=1 1:out=1" && !game.act(1, "back", 1) && !game.act(1, "fall", 1));
    CHECK(game.act(1, "reset", 1) && game.run(1).falls == 0 && game.run(1).last == 4 && game.run(1).allowed == 3);

    // Amounts that are no point's number do nothing
    for (const f32 amount : {0.0f, -1.0f, 0.5f, 1.5f, 5.0f, 65.0f, 1e30f, -1e30f, kNan, kInf, -kInf}) {
        const u64 before = hashOf(game.run(1));
        CHECK(!game.act(1, "reach", amount) && !game.act(1, "give", amount) && hashOf(game.run(1)) == before);
    }
    CHECK(game.act(1, "fall", kNan) && game.run(1).falls == 1); // an amount means nothing to a fall
}

// One row gives every point one player reaches to the whole team, but everyone falls alone
static void composedTeam() {
    Game game;
    const char* compose = "@format compose 1\nkind Pawn\n  use checkpoint\n    inOrder true\n    backwards true\nkind Zone\n  use test.trigger\norder\n  test.trigger\n  checkpoint\n  flow\n";
    std::vector<sys::FlowRow> rows;
    const std::string names[] = {"cp_1", "cp_2", "cp_3"};
    for (u32 n = 1; n <= 3; ++n) rows.push_back(row("test.trigger.enter", names[n - 1].c_str(), "checkpoint.reach", sys::FlowTarget::Other, static_cast<f32>(n)));
    rows.push_back(row("checkpoint.reached", "", "checkpoint.give", sys::FlowTarget::All));
    CHECK(game.start(compose, rows));
    game.join({0, 0, 0});
    game.join({0, 0, 1});
    game.pawns[0] = {10, 0, 0};
    game.step();
    CHECK(game.said() == "0:reached=1 1:reached=1" && game.run(1).at == 1);
    game.pawns[0] = {20, 0, 0};
    game.step();
    CHECK(game.said() == "0:reached=2 1:reached=2");

    // Joining late: at the start until the game gives it the others' point, or the next one is reached
    game.join({0, 0, 2});
    CHECK(furthest(game.parts, "Pawn", 8) == 2);
    game.step();
    CHECK(game.run(2).furthest == 0 && game.run(2).last == 4);
    CHECK(game.act(2, "give", static_cast<f32>(furthest(game.parts, "Pawn", 8))) && game.run(2).at == 2);
    // As the docs say: told in the tick after it was made, before the step, and moved there with the others' returns
    game.join({0, 0, 3});
    game.step();
    CHECK(game.run(3).last == 4 && game.run(3).at == 0);
    game.pawns[0] = {30, 0, 0};
    game.step();
    CHECK(game.run(3).at == 3 && game.run(2).at == 3 && game.run(1).at == 3); // also with inOrder: what was skipped doesn't matter

    CHECK(game.act(1, "fall", 1) && game.run(0).status == Status::Running && game.run(1).status == Status::Returning);
    CHECK(game.act(0, "reach", 2) && game.said().find("0:again=2") != std::string::npos && game.run(1).at == 3);

    // give and back between clearEvents and the step
    ++game.tick;
    game.runner.clearEvents();
    game.join({0, 0, 4});
    follow(*game.parts.edit<Run>("Pawn", 4, "checkpoint"), game.course, game.pawns[4]);
    CHECK(game.act(4, "give", static_cast<f32>(furthest(game.parts, "Pawn", 8))) && game.act(4, "back", 0) && game.run(4).falls == 0);
    game.runner.step(game.parts, game.tick);
    u32 moved = 0;
    forEachReturned(game.runner, game.parts, "Pawn", [&](u32 slot, const Run& run) {
        ++moved;
        CHECK(slot == 4 && same(where(game.course, run, slot, game.pawns[4]).position, {31.5f, 0, -1.5f}));
    });
    CHECK(moved == 1);
    forEachReturned(game.runner, game.parts, "Match", [&](u32, const Run&) { ++moved; });
    CHECK(moved == 1);

    // Two who return in the same tick stand apart
    CHECK(game.act(3, "fall", 1));
    game.steps(mealkit::reflect::tickRate());
    CHECK(same(game.pawns[1], {31.5f, 0, 0}) && same(game.pawns[3], {30, 0, -1.5f}));
}

// Under kind Match there is one run: whoever reaches a point or falls, it is for everybody
static void composedShared() {
    Game game;
    game.kind = "Match";
    const char* compose = "@format compose 1\nkind Match\n  use checkpoint\n    returns 1\n    fallCheck true\n    everyone true\nkind Zone\n  use test.trigger\norder\n  test.trigger\n  checkpoint\n  flow\n";
    CHECK(game.start(compose, {row("test.trigger.enter", "cp_1", "checkpoint.reach", sys::FlowTarget::Other, 1), row("test.trigger.enter", "cp_3", "checkpoint.reach", sys::FlowTarget::Self, 3)}));
    game.join({0, 0, 0});
    game.join({30, 0, 0});
    game.step();
    CHECK(game.said() == "0:reached=3" && game.run(0).at == 3);
    game.join({0, 0, 0}); // late: the run is already there
    game.pawns[1] = {35, -11, 0};
    game.step();
    CHECK(game.said() == "0:fell=1" && game.run(0).falls == 1);
    game.steps(mealkit::reflect::tickRate());
    CHECK(game.said() == "0:returned=1" && same(game.pawns[0], {30, 0, 0}) && same(game.pawns[1], {31.5f, 0, 0}) && same(game.pawns[2], {28.5f, 0, 0}));
    game.step();
    CHECK(game.said().empty() && game.run(0).falls == 1); // moved, so not fallen again
    CHECK(game.runner.actMatch(game.parts, "checkpoint", "fall", 1, game.tick) && game.run(0).status == Status::Out);

    // Settings edited while the match runs (solo play): the run goes on with the new ones
    sys::Composition edited;
    std::vector<std::string> errors;
    CHECK(sys::parseComposition("@format compose 1\nkind Match\n  use checkpoint\n    returns 7\n    everyone true\nkind Zone\n  use test.trigger\norder\n  test.trigger\n  checkpoint\n", "game.compose", edited, errors));
    CHECK(game.runner.actMatch(game.parts, "checkpoint", "reset", 1, game.tick) && game.runner.actMatch(game.parts, "checkpoint", "give", 2, game.tick));
    CHECK(game.runner.reload(edited, mealkit::sim::Table<sys::FlowRow>{}, game.parts, game.tick, errors) && errors.empty());
    game.step();
    CHECK(game.run(0).at == 2 && game.run(0).allowed == 7 && game.run(0).falls == 0);

    // Both at once: a player's return is not the match's
    Game both;
    CHECK(both.start("@format compose 1\nkind Match\n  use checkpoint\nkind Pawn\n  use checkpoint\norder\n  checkpoint\n", {}));
    both.join({0, 0, 0});
    both.step();
    CHECK(both.act(0, "back", 1));
    u32 players = 0, matches = 0;
    forEachReturned(both.runner, both.parts, "Pawn", [&](u32, const Run&) { ++players; });
    forEachReturned(both.runner, both.parts, "Match", [&](u32, const Run&) { ++matches; });
    CHECK(players == 1 && matches == 0);

    // Without `everyone` only the object's own height counts
    Game own;
    CHECK(own.start("@format compose 1\nkind Pawn\n  use checkpoint\n    fallCheck true\norder\n  checkpoint\n", {}));
    own.join({0, 0, 0});
    own.join({0, -11, 0});
    own.step();
    CHECK(own.run(0).falls == 0 && own.run(1).falls == 1);
}

// The whole store as a snapshot: a late joiner's copy goes on the same
static void composedSnapshot() {
    const auto make = [](Game& game) {
        CHECK(game.start("@format compose 1\nkind Pawn\n  use checkpoint\n    fallCheck true\norder\n  checkpoint\n", {}));
        game.join({0, 0, 0});
        game.join({0, 0, 0});
    };
    const auto play = [](Game& game, u32 ticks) {
        for (u32 i = 0; i < ticks; ++i) {
            const u32 at = game.tick % 50;
            if (at == 10) game.act(game.tick / 50 % 2, "reach", static_cast<f32>(game.tick / 50 + 1));
            if (at == 20) game.pawns[game.tick / 50 % 2].y = -20.0f;
            game.step();
        }
    };
    Game a, b;
    make(a), make(b);
    play(a, 200);
    play(b, 65); // in the middle of a wait
    CHECK(b.run(1).status == Status::Running && b.run(0).falls == 1);
    Game c;
    make(c);
    c.parts = b.parts;
    c.pawns = b.pawns;
    c.tick = b.tick;
    play(b, 135);
    play(c, 135);
    for (u32 slot = 0; slot < 2; ++slot) {
        CHECK(hashOf(a.run(slot)) == hashOf(b.run(slot)) && hashOf(a.run(slot)) == hashOf(c.run(slot)));
        CHECK(a.run(slot).falls == 2);
    }
    CHECK(a.run(0).furthest == 3 && a.run(1).furthest == 4);
}

// ---------------------------------------------------------------- The screen

struct FakeStrings {
    std::map<std::string, std::string, std::less<>> lines;
    bool has(std::string_view k) const { return lines.find(k) != lines.end(); }
    const std::string& get(std::string_view k) const { return lines.find(k)->second; }
};

static void view() {
    Course course;
    std::vector<std::string> errors;
    CHECK(build(course, {point(1, {}), point(2, {}, "level.bridge"), point(3, {}, "The tower")}, errors));
    FakeStrings strings;
    strings.lines["level.bridge"] = "Old bridge";
    const u32 rate = mealkit::reflect::tickRate();
    const Tuning t = tuned(2 * rate, 0, 2);
    CheckpointVm vm;
    Run run;
    fill(vm, run, Course{}, 0, strings, 50);
    CHECK(!vm.course && vm.ratio == 0.0f && !vm.reached && !vm.finished && !vm.returning && !vm.limited && !vm.out && vm.progress == "0 / 0");

    follow(run, course);
    reach(run, t, 1, 100);
    fill(vm, run, course, 100, strings, 50);
    CHECK(vm.course && vm.reached && !vm.finished && vm.name.empty() && vm.progress == "1 / 3");
    reach(run, t, 2, 110);
    fill(vm, run, course, 159, strings, 50);
    CHECK(vm.reached && vm.name == "Old bridge" && vm.progress == "2 / 3" && vm.ratio > 0.66f && vm.ratio < 0.67f);
    fill(vm, run, course, 160, strings, 50);
    CHECK(!vm.reached && vm.name.empty());
    reach(run, t, 3, 170);
    fill(vm, run, course, 171, strings, 50);
    CHECK(vm.finished && !vm.reached && vm.name == "The tower" && vm.ratio == 1.0f);

    fall(run, t, 300);
    fill(vm, run, course, 300, strings);
    CHECK(vm.returning && vm.time == "2" && vm.limited && vm.returnsLeft == "1" && !vm.out);
    fill(vm, run, course, 300 + rate, strings);
    CHECK(vm.time == "1");
    fill(vm, run, course, 300 + 2 * rate - 1, strings);
    CHECK(vm.time == "1");
    step(run, t, 300 + 2 * rate);
    fall(run, t, 500), back(run, t, 501), fall(run, t, 502);
    fill(vm, run, course, 502, strings);
    CHECK(vm.out && !vm.returning && vm.returnsLeft == "0" && vm.time == "0");

    // Of points with the same number the name of the one that was touched, and no name while that isn't known
    Course ways;
    CHECK(build(ways, {point(1, {0, 0, 0}, "Bridge"), point(1, {0, 0, 50}, "Tunnel"), point(2, {9, 0, 0}, "Gate"), point(2, {9, 0, 50}, "Gate")}, errors));
    Run way;
    follow(way, ways, {0, 0, 49});
    reach(way, t, 1, 600);
    fill(vm, way, ways, 600, strings, 50);
    CHECK(vm.reached && vm.name.empty());
    follow(way, ways, {0, 0, 49});
    fill(vm, way, ways, 601, strings, 50);
    CHECK(vm.reached && vm.name == "Tunnel");
    reach(way, t, 2, 610);
    fill(vm, way, ways, 610, strings, 50);
    CHECK(vm.finished && way.which == kNone && vm.name == "Gate");

    // A loaded run shows no notice
    load(run, course, save(run, course));
    fill(vm, run, course, 3, strings, 50);
    CHECK(vm.progress == "3 / 3" && !vm.reached && !vm.finished);
}

// The words and the values the .ui file asks for are there, in both languages
static void files(const std::string& folder) {
    const auto read = [&](const char* name) {
        std::ifstream in(folder + name, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    };
    const std::string ui = read("/assets/ui/checkpoint_hud.ui"), en = read("/assets/strings/en.txt"), ko = read("/assets/strings/ko.txt");
    std::set<std::string> fields;
    const auto& type = mealkit::reflect::typeOf<CheckpointVm>();
    for (const auto& field : type.fields) fields.insert(field.name);
    std::istringstream lines(ui);
    std::string line;
    u32 keys = 0, values = 0;
    std::set<std::string> used;
    while (std::getline(lines, line)) {
        std::istringstream words(line);
        std::string what, value;
        words >> what >> value;
        if (what == "key") {
            ++keys;
            CHECK(en.find("\n" + value + " = ") != std::string::npos && ko.find("\n" + value + " = ") != std::string::npos);
        } else if (what == "visible" || what == "widthRatio" || what == "content") {
            ++values;
            if (what == "content") value = value.substr(1, value.size() - 2);
            CHECK(fields.count(value) == 1);
            used.insert(value);
        }
    }
    CHECK(keys == 6 && values == 12 && used == fields);
}

// The events, actions, outputs and settings that docs/index.md names exist
static void docs(const std::string& folder) {
    std::ifstream in(folder + "/docs/index.md", std::ios::binary);
    const sys::Info* info = sys::find("checkpoint");
    CHECK(info != nullptr);
    if (!info) return;
    const auto listed = [](const std::vector<const char*>& list, const std::string& name) {
        return std::any_of(list.begin(), list.end(), [&](const char* known) { return name == known; });
    };
    std::string line;
    u32 rows = 0, settings = 0;
    bool compose = false;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string what, value;
        words >> what >> value;
        if (what == "use") compose = value == "checkpoint" && line[0] == ' ';
        else if (line.rfind("    ", 0) != 0) compose = false;
        else if (compose) {
            ++settings;
            CHECK(info->tuning->field(what.c_str()) != nullptr);
        }
        if (value.rfind("checkpoint.", 0) != 0) continue;
        const std::string name = value.substr(11);
        if (what != "when" && what != "run") continue;
        ++rows;
        CHECK(listed(what == "when" ? info->events : info->actions, name));
    }
    CHECK(rows == 5 && settings == 6);
    CHECK(listed(info->outputs, "damageTaken") && listed(info->outputs, "courseProgress"));
}

int main() {
    courses();
    reaching();
    falling();
    places();
    saving();
    determinism();
    composedEach();
    composedTeam();
    composedShared();
    composedSnapshot();
    view();
    files(CHECKPOINT_MODULE_DIR);
    docs(CHECKPOINT_MODULE_DIR);
    if (g_failed) {
        std::printf("%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("checkpoint tests passed\n");
    return 0;
}
