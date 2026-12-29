#pragma once

#include "checkpoint/sim/Checkpoint.h"

#include "mealkit/core/Hash.h"

// Keeping the furthest point between matches (docs/index.md "Saving"). Saved is a field for the game's SaveData. A point with a name is found
// again by it, so points may be added and renumbered between versions of the game; one without a name by its number.
// In multiplayer a run that affects the match must be the same on every peer: send Saved with the match start data, then load() it.
namespace checkpoint {

MEALKIT_STRUCT(Saved) {
    MEALKIT_FIELD(u64, key, 0, "Point (from its name, 0: it has none)");
    MEALKIT_FIELD(u32, number, 0, "Its number (0: no point reached)");
};

inline Saved save(const Run& run, const Course& course) {
    Saved out;
    out.number = run.furthest;
    for (const Point& p : course.points) {
        if (p.number != run.furthest || p.number == 0 || p.name.empty()) continue;
        out.key = mealkit::fnv1a(p.name.c_str());
        break;
    }
    return out;
}

// Begins the run at the saved point. false: at the start, because nothing was saved or the course no longer has the point.
inline bool load(Run& run, const Course& course, const Saved& saved) {
    reset(run);
    follow(run, course);
    u32 number = saved.key ? 0u : std::min(saved.number, course.last);
    for (const Point& p : course.points)
        if (saved.key && mealkit::fnv1a(p.name.c_str()) == saved.key) number = p.number;
    run.furthest = run.at = number; // reachedTick stays 0: nothing was reached now
    return number > 0;
}

} // namespace checkpoint
