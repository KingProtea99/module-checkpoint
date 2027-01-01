# Checkpoints

Points of a level that players reach in order, and the way back to them after a fall. For platformers, obstacle courses and co-op levels: a player who falls waits a moment and stands at the last checkpoint again. Each player can have their own, or the team shares them.

- Version 0.1.0, engine 0.9.74, no other source modules needed (`objects` for trigger zones and `health` for dying go well with it)
- State: `checkpoint::Run` (point numbers and ticks: it is hashed, saved in snapshots and rewound like other state)
- Simulation: `sim/Checkpoint.h` (rules), `sim/CheckpointSave.h` (keeping them between matches), `sim/CheckpointSystem.h` (module composition), screen: `view/CheckpointView.h`
- UI: `modules/checkpoint/ui/checkpoint_hud.ui` (view model `checkpoint::CheckpointVm`)

![Progress and the notice of a reached checkpoint](images/hud.png)

Laps around a track are something else: see the engine's racing sample.

## In the editor

[Modules] > checkpoint > **Demo**, once the project's game code is built. Run a small course with two others, fall into the gaps and come back. Try the wait, the protection, a limit of returns and points for the whole team. The window ends with the code a game needs for it.

![The checkpoint demo](images/demo.png)

## Placing checkpoints

A checkpoint is an object of your level with a number. The game declares it once, then a designer places it in MkRender like any other object:

```cpp
// sim/Objects.h: an area. Its number is its place in the course
MEALKIT_OBJECT(Checkpoint) {
    static constexpr const char* kObjectLabel = "Checkpoint";
    static constexpr mealkit::u32 kObjectFlags = mealkit::reflect::kObjectArea;
    MEALKIT_FIELD(mealkit::u32, number, 1, "Number in the course (0: the start)|range=0..64");
    MEALKIT_FIELD(std::string, title, "", "Name shown when it is reached (or a strings key)");
    MEALKIT_FIELD(std::string, tag, "", "Tag (`from` in flow.table)|pick=list:flow.from");
};
```

- Number them 1, 2, 3 and so on without a gap, at most 64 points. The highest number is the last checkpoint.
- Number 0 is where a run begins. Without one, players who fall before the first checkpoint return to the game's own spawn point.
- Two points may have the same number: a way over the roof and one through the cellar. Either one counts, and players return to the one they touched.
- Players look along the object's forward direction (+z) when they return.

Read them when the match starts, from the level in world coordinates (`scene::flattened`):

```cpp
// sim/World.h, in World (not state: it comes from the level)
checkpoint::Course course;

// sim/World.cpp, at match start
std::vector<checkpoint::Point> points;
for (const scene::Entity& e : level.entities) {
    if (!e.is<Checkpoint>()) continue;
    const Checkpoint object = scene::readObject<Checkpoint>(e);
    points.push_back({object.number, {e.position.x, scene::areaBounds(e).min.y, e.position.z}, e.rotation, object.title});
}
std::vector<std::string> errors;
if (!checkpoint::build(course, std::move(points), errors))
    for (const std::string& error : errors) MEALKIT_ERROR("%s", error.c_str());
```

`build` sorts the points and names what is wrong (`checkpoint 5 'tower': there is no checkpoint 4 before it`). With a mistake the course is empty: no checkpoint counts until it is fixed.

## Adding

```
tools\module.ps1 add -Project <your project> checkpoint
```

With module composition a designer decides the rest in data: see "Designer surface" below. A game that calls the functions itself keeps a `Run` per player:

```cpp
#include "checkpoint/sim/Checkpoint.h"
MEALKIT_FIELD(checkpoint::Run, run, {}, "Checkpoints");          // in PlayerSlot
MEALKIT_FIELD(checkpoint::Tuning, checkpoint, {}, "Checkpoints"); // in Tuning

// Every tick, for every player
const checkpoint::Tuning& t = world.tuning.checkpoint;
checkpoint::follow(slot.run, world.course, position);
checkpoint::reach(slot.run, t, checkpoint::nearby(world.course, position, 2.0f), tick);
if (checkpoint::fallen(t, position)) checkpoint::fall(slot.run, t, tick);
if (checkpoint::step(slot.run, t, tick)) {
    const checkpoint::Place place = checkpoint::where(world.course, slot.run, player, position);
    if (place.found) teleport(world, player, place.position, place.facing);
    else respawn(world, player); // no checkpoint reached and no number 0 in the level: your own spawn point
}
```

`nearby` finds the checkpoint within 2 m. `reach` returns whether that was new (`First`), an earlier point taken again (`Again`) or nothing. Call `fall` also where a player dies. `teleport` and `respawn` are your game's: move the player in the same tick, or the player is still below the fall height in the next one.

## Designer surface

System `checkpoint`, for module composition (engine docs/MODULES.md "Composition").

| | |
|---|---|
| Attaches to | the players' object kind (`Pawn`), or the match (`kind Match`) for one everybody shares |
| Numbers | `inOrder`, `backwards`, `returnDelay`, `protection`, `returns`, `fallCheck`, `fallHeight`, `everyone` (below) |
| Rows | none |
| Scene objects | the game declares the checkpoint object ("Placing checkpoints") |
| Events | `reached`, `again` (value: the point's number), `finished` (the last point, after its `reached`), `fell`, `returned`, `out` (fell with no return left, after its `fell`) |
| Actions | `reach`, `give` (`amount`: the point's number), `fall`, `back` (return at once), `reset` (from the start, with no falls) |
| Outputs | `courseProgress` (0: start, 1: last point), `damageTaken` (0 while protected, otherwise 1) |
| UI bindings | `checkpoint::CheckpointVm`: `course`, `progress`, `ratio`, `reached`, `finished`, `name`, `returning`, `time`, `limited`, `returnsLeft`, `out` |
| Rule conditions and effects | none |

| Setting | Meaning |
|---|---|
| `inOrder` | No point can be skipped: after 2 only 3 counts. Off: a later point counts, whatever was left out |
| `backwards` | An earlier point can be taken again, and players return to the one they touched last. The progress stays |
| `returnDelay` | Seconds from the fall to the return |
| `protection` | Seconds of protection after it |
| `returns` | How many falls a player comes back from, 0: any number. One more and the player is out |
| `fallCheck`, `fallHeight` | With the check on, being below this height is a fall |
| `everyone` | Under `kind Match`: anybody below the fall height is a fall |

### Each player for themselves

```
kind Pawn
  use checkpoint
    returnDelay 1.5
    fallCheck true
    fallHeight -10
  use health
    damageTaken @checkpoint.damageTaken

kind Checkpoint
  use objects.trigger

order
  objects.trigger
  checkpoint
  health
  flow
```

A row for each number says that whoever enters the zone has reached the point. Zones with the same number can have the same tag:

```
row checkpoint_2
when objects.trigger.enter
from cp_2
run checkpoint.reach
target Other
amount 2

row died
when health.died
run checkpoint.fall

row alive_again
when checkpoint.returned
run health.revive
```

The line `damageTaken @checkpoint.damageTaken` lets no damage through while a player is protected. The combat kit has rows of its own for coming back to life (`health.respawn`): take those out, so that only one of the two brings the player back.

### The whole team gets each checkpoint

One more row passes every reached point on to everybody. Each player still falls alone:

```
row for_the_team
when checkpoint.reached
run checkpoint.give
target All
```

`give` ignores what was skipped, so players far behind get the point too, and each of them reports `reached` for it. A row with an `amount` on `reached` or `again` gets it times the point's number: `amount 10` gives 30 for point 3. For the same amount at every point, use a row for each zone.

### One run for everybody

```
kind Match
  use checkpoint
    returns 5
    fallCheck true
    everyone true
```

Points, falls and returns belong to the match. When one player falls, everybody goes back. Flow rows need no `target`. A row `when checkpoint.out`, `run matchflow.finishRound`, `amount -1` ends the round without a winner.

### The code around it

The system doesn't know the level or your characters. The game gives it the course before the step and moves who returns after it:

```cpp
// sim/Zones.cpp: the checkpoint object is a trigger zone
MEALKIT_SCENE_PART(checkpointZone, Checkpoint, "objects.trigger", objects::Trigger) {
    const scene::Bounds b = scene::areaBounds(entity);
    part.center = (b.min + b.max) * 0.5f;
    part.halfSize = (b.max - b.min) * 0.5f;
    return object.tag;
}

// sim/World.cpp, every tick. slots, positions, count: the characters, the same as for setVisitors
#include "checkpoint/sim/CheckpointSystem.h"
checkpoint::follow(state.parts, "Pawn", slots, positions, count, course);
systems.setVisitors("Pawn", slots, positions, count);
systems.step(state.parts, state.tick);
checkpoint::forEachReturned(systems, state.parts, "Pawn", [&](u32 slot, const checkpoint::Run& run) {
    const checkpoint::Place place = checkpoint::where(course, run, slot, positionOf(slot));
    if (place.found) teleport(slot, place.position, place.facing);
    else respawn(slot); // your own spawn point: nothing reached yet, and the level has no checkpoint 0
});
```

For the shared run, call `checkpoint::follow(state.parts, course)` and `forEachReturned` with `"Match"`, and move every player there: `where(course, run, player, position)`.

- The fall height is checked for the objects given to `setVisitors`, so give it the kind that has the checkpoints.
- A `Run` belongs to its object. If your game removes the character on death and makes a new one, keep the character until `returned`, or copy its `Run` to the new one with `parts.edit<checkpoint::Run>`.

## Joining late

A player who joins begins at the start. To bring them to the others, give them the furthest point in the tick after their character was made, between `follow` and `systems.step`:

```cpp
const u32 number = checkpoint::furthest(state.parts, "Pawn", state.pawns.capacity());
systems.act(state.parts, "Pawn", pawnId, "checkpoint", "give", static_cast<f32>(number), state.tick);
systems.act(state.parts, "Pawn", pawnId, "checkpoint", "back", 0, state.tick); // forEachReturned puts them there
```

Without this code, a team that shares its points brings them along with the next one it reaches. Under `kind Match` there is nothing to do.

## The screen

```cpp
#include "checkpoint/view/CheckpointView.h"
if (const checkpoint::Run* run = checkpoint::runOf(state.parts, "Pawn", slot))
    checkpoint::fill(vm, *run, world.course, state.tick, ctx.strings);
```

Put `use checkpoint modules/checkpoint/ui/checkpoint_hud.ui` in your HUD, or copy the file to change its look. It shows the progress (3 / 8), "Checkpoint reached" with the point's name for 2.5 seconds (the one that was touched; a run everyone shares shows no name when points with the same number have different ones), the seconds until the return, and the returns left when they are limited. The words are in `assets/strings` in English and Korean; a line with the same key in your project wins.

## Saving

```cpp
#include "checkpoint/sim/CheckpointSave.h"
MEALKIT_FIELD(checkpoint::Saved, checkpoint, {}, "Checkpoint"); // in SaveData, one per level

save.checkpoint = checkpoint::save(run, course);                // when the match ends
checkpoint::load(run, course, saved);                           // at match start: false when it begins at the start
```

Only the furthest point is kept, not the falls. A point with a name is found again by its name, so a new version of your level may add checkpoints and number them anew. Renaming it loses the save. A point without a name is found by its number. In multiplayer every peer needs the same `saved`: send the host's with the match start data. After `load`, put the player at `where`.

## Rules

- Standing on the point one returns to does nothing, so `reach` may be called every tick.
- A fall counts once: until the return, more falls are ignored. Points still count while waiting.
- The return is exactly `returnDelay` after the fall, on the same tick on every peer. With 0 it is in the next step.
- `back` ends the wait or puts a stuck player back. It is not a fall and costs no return.
- The next fall ends the protection. Falling is never prevented by it: what it protects from is the game's rule.
- Once out, only `reset` goes on. It doesn't move the player: `back` after it does.
- Players who return to the same point stand 1.5 m apart, up to 16 places beside and behind each other. A player's place depends only on the slot. Keep that much ground free around a checkpoint, or give `where` a smaller distance.
- An amount that is no point's number (0, 2.5, -1, more than the last) does nothing.

## Reference

| Function | What it does |
|---|---|
| `build` | The level's points to a `Course`, with what is wrong in them |
| `follow` | Tells a run its course and where the player is, every tick |
| `reach`, `give` | A point was reached by the player; by someone else |
| `fall`, `back`, `step` | A fall; return at once; every tick (true: returns now) |
| `reset` | From the start again |
| `where` | The place and direction to stand at |
| `nearby`, `fallen` | The point near a position; below the fall height |
| `finished`, `progress`, `isProtected`, `remaining`, `returnsLeft` | Queries |
| `save`, `load` (`CheckpointSave.h`) | Keeping the furthest point between matches |
| `runOf`, `follow`, `forEachReturned`, `furthest` (`CheckpointSystem.h`) | The composed system's runs, for rules and view code |
| `fill`, `textOf` (`CheckpointView.h`) | Values for the screen |

## Version history

- 0.1.1: the game text in Japanese, Chinese (Simplified and Traditional), Spanish, French, German and Brazilian Portuguese (machine translated)
- 0.1.0: first version
