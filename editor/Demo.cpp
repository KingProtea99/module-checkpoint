// A course seen from the side: three runners, gaps to fall into, and two ways past the third checkpoint.
#include "checkpoint/sim/Checkpoint.h"

#include "mealkit/core/DetMath.h"
#include "mealkit/core/Random.h"
#include "mealkit/editor/ModuleDemo.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

using mealkit::f32;
using mealkit::u32;
using mealkit::Vec3;
using namespace checkpoint;

constexpr u32 kRunners = 3;
constexpr f32 kWide = 36.0f, kBottom = -3.6f, kTop = 6.0f;
constexpr f32 kJump = 9.8f, kPull = 20.0f, kSpeed = 5.5f;
const char* const kNames[kRunners] = {"You", "Ann", "Ben"};
const ImU32 kColors[kRunners] = {IM_COL32(255, 196, 92, 255), IM_COL32(120, 190, 255, 255), IM_COL32(236, 130, 190, 255)};

struct Ground {
    f32 from, to, top;
    bool plank; // thin: one can jump through it from below
};
constexpr Ground kGround[] = {{0.0f, 7.0f, 0.0f, false}, {9.0f, 14.0f, 0.5f, false}, {16.0f, 23.5f, 0.0f, false}, {17.0f, 22.0f, 2.6f, true}, {25.5f, 29.5f, 0.8f, false}, {31.5f, 36.0f, 0.4f, false}};

struct Runner {
    Vec3 at;
    f32 up = 0.0f; // speed
    bool standing = true, missed = false;
    Run run;
};

std::vector<Point> levelPoints() {
    const auto point = [](u32 number, f32 x, f32 y, const char* name) {
        Point p;
        p.number = number;
        p.position = {x, y, 0};
        p.facing = mealkit::detYawQuat(mealkit::kDetHalfPi); // to the right
        p.name = name;
        return p;
    };
    return {point(0, 2.6f, 0.0f, ""), point(1, 5.4f, 0.0f, ""), point(2, 11.5f, 0.5f, ""), point(3, 20.0f, 0.0f, "below"), point(3, 20.0f, 2.6f, "above"), point(4, 27.5f, 0.8f, ""), point(5, 34.5f, 0.4f, "")};
}

// Walks towards `toX`, falls, lands and stops at walls
void move(Runner& r, f32 toX, f32 dt) {
    const f32 before = r.at.y, way = std::clamp(toX - r.at.x, -kSpeed * dt, kSpeed * dt);
    f32 x = std::clamp(r.at.x + way, 0.2f, kWide - 0.2f);
    for (const Ground& g : kGround)
        if (!g.plank && r.at.y < g.top - 0.01f && x > g.from && x < g.to) x = r.at.x; // the side of the ground
    r.at.x = x;
    r.up -= kPull * dt;
    r.at.y += r.up * dt;
    r.standing = false;
    for (const Ground& g : kGround)
        if (x >= g.from && x <= g.to && before >= g.top - 0.01f && r.at.y <= g.top && r.up <= 0.0f) {
            r.at.y = g.top;
            r.up = 0.0f;
            r.standing = true;
        }
}

// The end of the ground someone stands on
f32 edge(const Runner& r) {
    f32 to = r.at.x;
    for (const Ground& g : kGround)
        if (r.at.x >= g.from && r.at.x <= g.to && std::fabs(g.top - r.at.y) < 0.01f) to = g.to;
    return to;
}

} // namespace

MEALKIT_MODULE_DEMO(checkpoint_demo, "checkpoint", "Run a course, fall into a gap and come back") {
    static mealkit::editor::ModuleDemo demo = mealkit::editor::ModuleDemo::atGameRate();
    static Course course;
    static Runner runners[kRunners];
    static Tuning tuning;
    static mealkit::Pcg32 random(5);
    static f32 aim = 2.6f, wait = 1.0f, protect = 1.5f;
    static int returns = 0;
    static bool team = false, jump = false;

    const u32 steps = demo.begin(window, "Checkpoints remember how far each player got, and say when and where to come back after a fall. The rules only count point numbers and ticks, so "
                                         "the way back is the same on every machine.");
    if (demo.restarted()) {
        std::vector<std::string> errors;
        build(course, levelPoints(), errors);
        random = mealkit::Pcg32(5);
        jump = false;
        for (u32 i = 0; i < kRunners; ++i) {
            runners[i] = {};
            follow(runners[i].run, course);
            runners[i].at = where(course, runners[i].run, i, {}, 1.2f).position;
        }
        aim = runners[0].at.x;
    }
    tuning.returnDelay = mealkit::Ticks::seconds(wait);
    tuning.protection = mealkit::Ticks::seconds(protect);
    tuning.returns = static_cast<u32>(returns);
    tuning.fallCheck = true;
    tuning.fallHeight = -2.4f;

    const auto reachedPoint = [&](u32 who, u32 number, const char* how) {
        demo.event("%s: checkpoint %u%s%s", kNames[who], number, how, finished(runners[who].run) ? ", the last one" : "");
    };
    const auto fell = [&](u32 who) {
        const Fell what = fall(runners[who].run, tuning, demo.tick());
        if (what == Fell::Returning && runners[who].run.at) demo.event("%s: fell, returns to checkpoint %u", kNames[who], runners[who].run.at);
        else if (what == Fell::Returning) demo.event("%s: fell, returns to the start", kNames[who]);
        if (what == Fell::Out) demo.event("%s: fell, and no return is left", kNames[who]);
    };
    const auto placeAgain = [&](u32 who) {
        Runner& r = runners[who];
        r.at = where(course, r.run, who, r.at, 1.2f).position;
        r.up = 0.0f;
        r.missed = false;
        if (who == 0) aim = r.at.x;
        demo.event("%s: back, protected for %.1f s", kNames[who], static_cast<double>(tuning.protection.toSeconds()));
    };
    for (u32 i = 0; i < steps; ++i) {
        const u32 tick = demo.nextTick();
        const f32 dt = mealkit::Ticks{1}.toSeconds();
        for (u32 who = 0; who < kRunners; ++who) {
            Runner& r = runners[who];
            if (step(r.run, tuning, tick)) placeAgain(who);
            if (r.run.status != Status::Running) continue;
            f32 to = aim;
            bool jumps = jump && who == 0;
            if (who > 0) { // the others run by themselves, and now and then jump too late
                to = tick > 20 * who ? 34.5f - 1.2f * static_cast<f32>(who) : r.at.x;
                if (r.standing && !r.missed && to > r.at.x + 0.1f && edge(r) - r.at.x < 0.5f) {
                    r.missed = random.next() % 4 == 0;
                    jumps = !r.missed;
                }
            }
            if (jumps && r.standing) r.up = kJump;
            move(r, to, dt);
            const u32 number = nearby(course, r.at, 1.7f);
            const Reached reached = reach(r.run, tuning, number, tick);
            follow(r.run, course, r.at); // remembers which of the two third checkpoints it was
            if (reached != Reached::No) reachedPoint(who, number, reached == Reached::Again ? " again" : "");
            if (reached == Reached::First && team)
                for (u32 other = 0; other < kRunners; ++other)
                    if (give(runners[other].run, number, tick)) reachedPoint(other, number, " from the team");
            if (fallen(tuning, r.at)) fell(who);
        }
        jump = false;
    }

    const auto c = demo.canvas("##course", 0.0f, 236.0f);
    const f32 px = c.size.x / kWide, py = c.size.y / (kTop - kBottom);
    if (c.hovered) aim = c.mouse.x / px;
    if (c.clicked) jump = true;
    // From the side, a little from above: what is farther away (z) is higher and to the right
    const auto at = [&](Vec3 p) { return c((p.x + p.z * 0.28f) * px, (kTop - p.y - p.z * 0.2f) * py); };
    const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text), dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const f32 deep = 1.9f;
    for (f32 x = 0.0f; x < c.size.x; x += 14.0f) c.draw->AddLine(ImVec2(c.at.x + x, at({0, tuning.fallHeight, 0}).y), ImVec2(c.at.x + x + 7.0f, at({0, tuning.fallHeight, 0}).y), IM_COL32(222, 92, 82, 200), 1.5f);
    for (const Ground& g : kGround) {
        const Vec3 a{g.from, g.top, -deep}, b{g.to, g.top, -deep}, d{g.to, g.top, deep}, e{g.from, g.top, deep};
        c.draw->AddQuadFilled(at(a), at(e), at(d), at(b), g.plank ? IM_COL32(132, 104, 74, 255) : IM_COL32(86, 112, 88, 255));
        const f32 under = g.plank ? g.top - 0.3f : kBottom - 1.0f;
        c.draw->AddRectFilled(at(a), at({g.to, under, -deep}), g.plank ? IM_COL32(96, 74, 52, 255) : IM_COL32(58, 68, 62, 255));
        const f32 side = g.plank ? 0.3f : g.top - kBottom + 1.0f;
        c.draw->AddQuadFilled(at(b), at(d), at(d - Vec3{0, side, 0}), at(b - Vec3{0, side, 0}), g.plank ? IM_COL32(78, 60, 42, 255) : IM_COL32(46, 54, 50, 255));
    }
    const Run& mine = runners[0].run;
    for (u32 i = 0; i < course.points.size(); ++i) {
        const Point& p = course.points[i];
        if (p.number == 0) continue;
        const ImVec2 foot = at(p.position + Vec3{0, 0, deep}), top(foot.x, foot.y - 1.9f * py);
        const bool lit = p.number <= mine.furthest, here = i == mine.which;
        c.draw->AddLine(foot, top, lit ? text : dim, 2.0f);
        const ImVec2 flag[] = {top, ImVec2(top.x + 24.0f, top.y + 9.0f), ImVec2(top.x, top.y + 18.0f)};
        c.draw->AddTriangleFilled(flag[0], flag[1], flag[2], here ? kColors[0] : lit ? IM_COL32(142, 229, 155, 255) : IM_COL32(110, 116, 122, 255));
        char number[8];
        std::snprintf(number, sizeof(number), "%u", p.number);
        c.draw->AddText(ImVec2(top.x - ImGui::CalcTextSize(number).x - 5.0f, top.y), lit ? text : dim, number);
    }
    // Farthest first
    u32 order[kRunners] = {0, 1, 2};
    std::sort(order, order + kRunners, [&](u32 a, u32 b) { return runners[a].at.z != runners[b].at.z ? runners[a].at.z > runners[b].at.z : a > b; });
    for (const u32 who : order) {
        const Runner& r = runners[who];
        if (r.run.status == Status::Returning) { // where it comes back, filling up
            const ImVec2 place = at(where(course, r.run, who, r.at, 1.2f).position + Vec3{0, 0.7f, 0});
            const f32 left = tuning.returnDelay.value ? static_cast<f32>(remaining(r.run, demo.tick())) / static_cast<f32>(tuning.returnDelay.value) : 0.0f;
            c.draw->AddCircle(place, 9.0f, dim, 0, 1.5f);
            c.draw->PathArcTo(place, 9.0f, -1.571f, -1.571f + 6.283f * (1.0f - left), 24);
            c.draw->PathStroke(kColors[who], 0, 3.0f);
            continue;
        }
        if (r.run.status == Status::Out) continue;
        const ImVec2 feet = at(r.at), head(feet.x, feet.y - 1.25f * py);
        c.draw->AddLine(ImVec2(feet.x, feet.y - 5.0f), ImVec2(feet.x, feet.y - 0.92f * py), kColors[who], 10.0f);
        c.draw->AddCircleFilled(ImVec2(feet.x, feet.y - 5.0f), 5.0f, kColors[who]);
        c.draw->AddCircleFilled(head, 6.0f, kColors[who]);
        if (isProtected(r.run, demo.tick())) c.draw->AddCircle(ImVec2(feet.x, feet.y - 0.7f * py), 21.0f, kColors[who], 0, 2.0f);
    }
    demo.endCanvas(c);

    demo.beginMain();
    demo.section("The runners");
    for (u32 who = 0; who < kRunners; ++who) {
        const Run& run = runners[who].run;
        char words[96], left[32] = "";
        if (run.allowed) std::snprintf(left, sizeof(left), ", returns left %u", returnsLeft(run));
        std::snprintf(words, sizeof(words), "%s  %u / %u, falls %u%s%s", kNames[who], run.furthest, run.last, run.falls, left, run.status == Status::Out ? ", out" : "");
        demo.bar(progress(run), words);
    }
    if (demo.button("Put me back") && back(runners[0].run, tuning, demo.tick())) placeAgain(0);
    ImGui::SameLine();
    if (demo.button("All from the start"))
        for (u32 who = 0; who < kRunners; ++who) {
            reset(runners[who].run);
            runners[who].at = where(course, runners[who].run, who, {}, 1.2f).position;
            runners[who].up = 0.0f;
            runners[who].missed = false;
        }
    demo.endMain();

    demo.beginSide();
    demo.section("Settings");
    ImGui::PushItemWidth(-FLT_MIN);
    ImGui::SliderFloat("##wait", &wait, 0.0f, 4.0f, "returns after %.1f s");
    ImGui::SliderFloat("##protect", &protect, 0.0f, 4.0f, "protected for %.1f s");
    ImGui::SliderInt("##returns", &returns, 0, 5, returns ? "%d returns allowed" : "any number of returns");
    ImGui::PopItemWidth();
    mkkit::checkbox("The team gets each checkpoint", &team);
    mkkit::checkbox("No checkpoint can be skipped", &tuning.inOrder);
    mkkit::checkbox("Earlier ones can be taken again", &tuning.backwards);
    demo.endSide();

    demo.lookFor({{"Point where you want to run, click to jump, and fall into a gap", "You wait at your checkpoint, then stand there with a ring: protected."},
                  {"Fall after the third checkpoint, once below and once from the planks", "Two points share the number 3: you return to the one you touched."},
                  {"Let the team have each checkpoint and stay where you are", "You get the others' points without going there, and return to them."},
                  {"Allow one return, then fall twice", "The second fall is the last: out, until you start again."}});
    demo.events();
    demo.code("checkpoint::Course course;                                        // in World: read from the level at match start with checkpoint::build\n"
              "MEALKIT_FIELD(checkpoint::Run, run, {}, \"Checkpoints\");           // in PlayerSlot\n"
              "\n"
              "checkpoint::follow(slot.run, course, position);\n"
              "checkpoint::reach(slot.run, t, checkpoint::nearby(course, position, 2.0f), tick);\n"
              "if (checkpoint::fallen(t, position)) checkpoint::fall(slot.run, t, tick);\n"
              "if (checkpoint::step(slot.run, t, tick)) {\n"
              "    const checkpoint::Place place = checkpoint::where(course, slot.run, playerIndex, position);\n"
              "    if (place.found) teleport(slot, place.position, place.facing);\n"
              "    else respawn(slot);                                           // your own spawn point: the level has no checkpoint 0\n"
              "}");
}
