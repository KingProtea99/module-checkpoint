#pragma once

#include "checkpoint/sim/Checkpoint.h"

#include <string>
#include <string_view>

// Checkpoint values for a view model (assets/ui/checkpoint_hud.ui). Fill it every frame with fill().
namespace checkpoint {

MEALKIT_VIEWMODEL(CheckpointVm) {
    MEALKIT_FIELD(bool, course, false, "The level has checkpoints (show the progress)");
    MEALKIT_FIELD(std::string, progress, {}, "Progress, \"3 / 8\"");
    MEALKIT_FIELD(f32, ratio, 0.0f, "Progress, 0 to 1");
    MEALKIT_FIELD(bool, reached, false, "A checkpoint was reached just now");
    MEALKIT_FIELD(bool, finished, false, "The last one was reached just now (instead of reached)");
    MEALKIT_FIELD(std::string, name, {}, "Its name");
    MEALKIT_FIELD(bool, returning, false, "Waiting for the return");
    MEALKIT_FIELD(std::string, time, {}, "Seconds until the return, \"2\"");
    MEALKIT_FIELD(bool, limited, false, "Returns are limited (show how many are left)");
    MEALKIT_FIELD(std::string, returnsLeft, {}, "Returns left");
    MEALKIT_FIELD(bool, out, false, "Fell with no returns left");
};

// Text of a key: the strings file line when there is one, otherwise the text itself.
// `strings` is anything with has(key) and get(key), such as ctx.strings (mealkit::loc::Strings).
template <class Strings>
inline std::string_view textOf(const Strings& strings, const std::string& key) {
    if (key.empty()) return {};
    if (strings.has(key)) return strings.get(key);
    return key;
}

// `noticeTicks`: how long "Checkpoint reached" stays
template <class Strings>
inline void fill(CheckpointVm& vm, const Run& run, const Course& course, u32 tick, const Strings& strings, u32 noticeTicks = mealkit::Ticks::seconds(2.5f)) {
    vm.course = run.last > 0;
    vm.progress = std::to_string(run.furthest) + " / " + std::to_string(run.last);
    vm.ratio = progress(run);
    const bool notice = run.at > 0 && run.reachedTick > 0 && tick - run.reachedTick < noticeTicks; // a loaded run has no reachedTick
    vm.finished = notice && run.at == run.last;
    vm.reached = notice && !vm.finished;
    // Which of several points with the number it was is known a tick later (follow), and never for a run everyone shares: until then
    // only a name they all have is shown
    const Point* shown = nullptr;
    bool sure = true;
    for (u32 i = 0; notice && i < course.points.size(); ++i) {
        const Point& p = course.points[i];
        if (p.number != run.at) continue;
        sure = i == run.which || !shown || (sure && p.name == shown->name);
        if (i == run.which || !shown) shown = &p;
        if (i == run.which) break;
    }
    vm.name.assign(shown && sure ? textOf(strings, shown->name) : std::string_view());
    vm.returning = run.status == Status::Returning;
    const u32 rate = mealkit::reflect::tickRate();
    vm.time = std::to_string((static_cast<u64>(remaining(run, tick)) + rate - 1) / rate); // rounded up: 0 only when it is over
    vm.limited = run.allowed > 0;
    vm.returnsLeft = std::to_string(returnsLeft(run));
    vm.out = run.status == Status::Out;
}

} // namespace checkpoint
