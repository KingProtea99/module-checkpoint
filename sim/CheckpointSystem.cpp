// Registers checkpoint for module composition (docs/index.md "Designer surface"): each object it is on has its own run, or everyone
// shares the one under kind Match
#include "checkpoint/sim/CheckpointSystem.h"

#include "mealkit/core/SystemRegistry.h"

namespace checkpoint {
namespace {

using mealkit::systems::Components;
using mealkit::systems::Context;
using mealkit::systems::kNoObject;

enum Action : u32 { kReach, kGive, kFall, kBack, kReset };
enum Output : u32 { kCourseProgress, kDamageTaken };

// `returned`, `fell`, `finished` and `out` have the value 1, so a row's amount is what its action gets. `reached` and `again` have the
// point's number: a row can pass it on.
void tellReached(Context& c, u32 slot, const Run& run, u32 event) {
    c.emit(event, slot, kNoObject, static_cast<f32>(run.at));
    if (event == kReached && finished(run)) c.emit(kFinished, slot);
}

bool drop(Context& c, Run& run, u32 slot) {
    const Fell fell = fall(run, c.tuningAs<Tuning>(), c.tick);
    if (fell == Fell::No) return false;
    c.emit(kFell, slot);
    if (fell == Fell::Out) c.emit(kOut, slot);
    return true;
}

// The heights are the visitors' (Runner::setVisitors): this object's own, or anybody's for the run everyone shares
bool belowFallHeight(const Context& c, const Tuning& t, u32 slot) {
    for (u32 i = 0; i < c.pointCount; ++i)
        if ((t.everyone || c.pointSlots[i] == slot) && fallen(t, c.points[i])) return true;
    return false;
}

void attach(Context& c, Run& run, u32) { run.allowed = c.tuningAs<Tuning>().returns; }

// The fall check comes first: who returns in this tick is still down there until the game has moved them
void stepAll(Context& c, Components<Run> all) {
    const Tuning& t = c.tuningAs<Tuning>();
    all.forEach([&](Run& run, u32 slot) {
        if (t.fallCheck && run.status == Status::Running && belowFallHeight(c, t, slot)) drop(c, run, slot);
        if (step(run, t, c.tick)) c.emit(kReturned, slot);
    });
}

// A point's number from a flow row's amount: whole and in range, otherwise 0
u32 numberOf(f32 amount) {
    if (!(amount >= 1.0f && amount <= static_cast<f32>(kMaxPoints))) return 0;
    const u32 number = static_cast<u32>(amount);
    return static_cast<f32>(number) == amount ? number : 0u;
}

bool act(Context& c, Run& run, u32 slot, u32 action, f32 amount) {
    const Tuning& t = c.tuningAs<Tuning>();
    switch (action) {
    case kReach: {
        const Reached reached = reach(run, t, numberOf(amount), c.tick);
        if (reached == Reached::No) return false;
        tellReached(c, slot, run, reached == Reached::First ? kReached : kAgain);
        return true;
    }
    case kGive:
        if (!give(run, numberOf(amount), c.tick)) return false;
        tellReached(c, slot, run, kReached);
        return true;
    case kFall: return drop(c, run, slot);
    case kBack:
        if (!back(run, t, c.tick)) return false;
        c.emit(kReturned, slot);
        return true;
    case kReset:
        reset(run);
        run.allowed = t.returns;
        return true;
    default: return false;
    }
}

// damageTaken means the same as in the effects module: a multiplier, 1 = as dealt. step() ends the protection, so this needs no tick
f32 output(const Run& run, u32 index) {
    if (index == kDamageTaken) return run.protection.readyTick ? 0.0f : 1.0f;
    return progress(run);
}

} // namespace

MEALKIT_SYSTEM(checkpoint, "checkpoint") {
    system.component<Run>();
    system.tuningType<Tuning>();
    system.events = {"reached", "again", "finished", "fell", "returned", "out"};
    system.actions = {"reach", "give", "fall", "back", "reset"};
    system.onInit<Run, &attach>();
    system.onStep<Run, &stepAll>();
    system.onAct<Run, &act>();
    system.outputs = {"courseProgress", "damageTaken"};
    system.onOutput<Run, &output>();
}

} // namespace checkpoint
