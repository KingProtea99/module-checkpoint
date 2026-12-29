#pragma once

#include "checkpoint/sim/Checkpoint.h"

#include "mealkit/core/Composition.h"

#include <cstring>

// The registered system "checkpoint" (sim/CheckpointSystem.cpp, docs/index.md "Designer surface"), for the game code around it. The system
// sees only its Runs: the game keeps the Course, tells the runs about it and moves who returns.
namespace checkpoint {

// The system's events, as in Runner::events()
enum SystemEvent : u32 { kReached, kAgain, kFinished, kFell, kReturned, kOut };

inline const Run* runOf(const mealkit::systems::ComponentStore& parts, const char* kind, u32 slot = 0) {
    return parts.find<Run>(kind, slot, "checkpoint");
}

// Before every Runner::step, with what Runner::setVisitors gets: the runs follow the course, those attached since the last tick too.
// Until then a run has no course and no point counts.
inline void follow(mealkit::systems::ComponentStore& parts, const char* kind, const u32* slots, const Vec3* points, u32 count, const Course& course) {
    for (u32 i = 0; i < count; ++i)
        if (Run* run = parts.edit<Run>(kind, slots[i], "checkpoint")) follow(*run, course, points[i]);
}
// The same for the run everyone shares (kind Match)
inline void follow(mealkit::systems::ComponentStore& parts, const Course& course) {
    if (Run* run = parts.edit<Run>(mealkit::systems::kMatchKind, 0, "checkpoint")) follow(*run, course);
}

// The furthest point any of them reached, to give to a player who joins late
inline u32 furthest(const mealkit::systems::ComponentStore& parts, const char* kind, u32 count) {
    u32 number = 0;
    for (u32 slot = 0; slot < count; ++slot)
        if (const Run* run = runOf(parts, kind, slot)) number = std::max(number, run->furthest);
    return number;
}

// After Runner::step: calls f(slot, run) for each one that returns in this tick, to be moved to where()
template <class F>
inline void forEachReturned(const mealkit::systems::Runner& runner, const mealkit::systems::ComponentStore& parts, const char* kind, F&& f) {
    for (const mealkit::systems::Runner::Fired& fired : runner.events()) {
        if (fired.event.event != kReturned || std::strcmp(fired.system->name, "checkpoint") != 0 || std::strcmp(fired.kind, kind) != 0) continue;
        if (const Run* run = runOf(parts, kind, fired.event.slot)) f(fired.event.slot, *run);
    }
}

} // namespace checkpoint
