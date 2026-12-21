# 0013. Show other players as a spawned NPC moved through its character controller

- **Date:** 2026-12-21
- **Status:** Superseded by [0014](0014-other-players-are-link.md): players are shown as Link, not an NPC. The spawning, moving, removing and AS findings below still hold.

## Context
Milestone 3 draws other players. The game has no second Link to borrow, so each remote player needs some actor in our world that we create, keep, and move to their smoothed pose (decision 0012) every frame.

What the 1.0.0 tests showed (offsets log, 2026-12-20 and 2026-12-21):
- `ActorCreator::requestCreateActor` from the game's main thread works, followed by `BaseProcHandle::releaseAndWakeProc` once the handle is ready. Our per-frame hook is the controller update (main+0xA30964), which runs on `MainThread`.
- Writing `Actor::mMtx` alone is undone every frame: the game copies it back from physics.
- Items and objects move when their main rigid body is moved (`RigidBody::setTransform`). NPCs and animals don't: they're driven by a `CharacterController`, and move when `CharacterController::setTransform` is used.
- With that, an apple, a travelling Hylian (`Npc_Road_001`), Beedle and a cucco all followed Link in a row.

## Decision
- Each other player gets one **`Npc_Road_001`** (a travelling Hylian) as a stand-in, spawned when they're within 400 units of us and moved to their smoothed pose every frame from the frame hook (`game/stand_ins.cpp`).
- Moving goes through `WriteActorTransform` (`game/actor_spawn.cpp`): set `mMtx`, then the character controller if the actor has one, else its main rigid body.
- The stand-in plays its own `Wait`, `Walk` or `Run` animation (`ASList::setASByName`), picked by its player's smoothed speed, and only set when it changes.
- When the world reloads (the player actor's address changes, e.g. a loading screen), all stand-ins are forgotten and spawned again, since the game has destroyed them.
- A stand-in is deleted (`BaseProc::deleteLater`) when its player leaves or goes more than 600 units away, and spawned again when they come back within 400.

## Consequences
- Other players look like a Hylian traveller, not Link, until a Link-like model is found (M4).
- The NPC's own AI still runs. It may turn, talk or react; we overwrite its position, facing and animation every frame. If that fights visibly, switching its AI off is the next step.
- Link's own actions (climbing, gliding, swimming, attacking) aren't shown: the stand-in only idles, walks or runs.
- An actor freed for any reason other than a world reload could be written after it's gone. The vtable check catches most of that, not all.
