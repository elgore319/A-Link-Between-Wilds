# Offsets log (BotW Switch 1.0.0)

We target **1.0.0, no update** since 2026-10-26 ([decision 0009](../decisions/0009-target-botw-1-0-0.md)); before that, 1.6.0. Every entry says which version its values are for. 1.5.0/1.6.0 values are references for porting, not values for `game_offsets.hpp`.

Newest entries at the top. Log dead ends too, marked ❌, so nobody repeats them. When a value goes into `game_offsets.hpp`, mark it ✅ and link the commit/PR.

Entry template:

```
## YYYY-MM-DD: <what>
- Value: main+0x... / field +0x...
- Status: ✅ in use | 🔍 candidate | ❌ ruled out
- How found: <steps, tools, what you saw>
- Verified by: <how you confirmed it, e.g. froze value and Link moved>
- Notes:
```

---

## 2026-12-21: a second Link (Dm_AlbwLink) on 1.0.0
- Value (1.0.0): no new code offsets. Data facts:
  - Only `GameROMPlayer` and `PauseMenuPlayer` use Link's resources; `GameROMPlayer`'s pack is inside `Pack/TitleBG.pack`.
  - A new actor pack needs `ResourceSizeTable` entries (it and the files in it); without them `requestCreateActor` succeeds but the handle never becomes ready.
  - Link's model has (at least) two body AS slots: slot 0 poses legs and root, slot 1 the body from the spine up. An empty slot 1 leaves the upper body in its bind pose.
- Status: ✅ verified in-game 2026-12-21 ([report](../test-reports/2026-12-21_134319-m1.md)).
- How found: the RomFS read straight from the .nsp (`tools/nsp_romfs.py`); the actor recipe follows other co-op mods (decision 0014).

## 2026-12-21: animations (AS) on 1.0.0
- Value (1.0.0):
  - `Actor::mASList` +0x560
  - `ASList::setASByName(this, const SafeString& name, int slot, int index, bool, float, float)` main+0xFD8FC8 (211 callers)
  - get the current AS name: main+0xFDA4D4 `(ASList*, int slot, int index) -> SafeString*`
- Status: ✅ verified in-game 2026-12-21 ([report](../test-reports/2026-12-21_004627-m1.md)): `Walk` and `Run` play on the travelling Hylian.
- How found: the AS names `"Wait"` and `"Walk"` in the code are mostly passed to two functions. main+0x1044484 is the AI actions' helper: it loads `[[action+8]+0x560]` (the actor's AS list), gets the current name with main+0xFDA4D4, and calls main+0xFD8FC8 only if the name differs. main+0xFD8FC8 itself walks the AS list's slots (+0xB8 count, +0xC0 array of 0x50-byte entries), looks the name up and applies it, matching the decomp's `ASList::setASByName` (208 bytes in 1.5.0, 220 here). Most callers pass slot 0, index 0, `true`, -1.0, -1.0.
- Notes: setting the AS that's already playing would restart it, so check first, as the game does.

## 2026-12-21: moving actors on 1.0.0
- Value (1.0.0):
  - `phys::RigidBody::setTransform(this, const Matrix34f&, bool propagate)` main+0xE10248 (176 callers); `RigidBody::setPosition` main+0xE10360. Both NaN-check their input, then call `MotionAccessor` (RigidBody +0xB8) vtable slot 2 / 3.
  - `Actor::mMainBody` +0x190
  - `Actor::getCharacterController` main+0x1059788: `[actor+0x578 (mPhysics)] + 0x80`
  - `phys::CharacterController::setTransform(this, const Matrix34f&)` main+0xDE12F4, `setPosition` main+0xDE1260: move the controller's body (+0x8, or +0x298 while fixed) with the RigidBody functions above
- Status: ✅ verified in-game 2026-12-21 ([follow test](../test-reports/2026-12-21_002100-follow.md))
- How found: RigidBody's pair are the only two functions that load `[x0+0xB8]` and jump through vtable slots 0x10/0x18 after a full NaN check. The controller's pair are the only neighbouring functions calling them; their 30 and 20 callers all call main+0x1059788 first, which matches `Actor::getCharacterController` in the decomp. Names and sizes match the decomp's 1.5.0 function list (`ksys::phys::CharacterController::setTransform`, 156 bytes).
- Verified by: writing only `Actor::mMtx` is undone every frame. With the rigid body, the apple follows Link; with the character controller, the traveller, Beedle and the cucco do too.
- Notes: the game copies `mMtx` back from physics each frame, so always move the body or controller.
- Also: `BaseProc::deleteLater(this, DeleteReason)` main+0x103BC3C (122 callers). Found by shifting the 1.5.0 address by the `isProcReady` difference and matching its shape (state 3 check, two name reads, `isHighPriorityThread`, lock, `setProcFlag`, `onDeleteRequested_` at vtable +0x58). Verified 2026-12-21: deleting a stand-in when its player leaves removes it cleanly.

## 2026-12-20: once-per-frame hook and first spawn on 1.0.0
- Value (1.0.0):
  - controller update (once per frame, `MainThread`): main+0xA30964, vtable slot main+0x1962728. It is the only caller of all five `nn::hid::GetNpadState` imports. (main+0xA3083C, the method before it, never runs.)
  - `BaseProcHandle::isProcReady` main+0x103D888 (unit state == 2), `getProc` main+0x103DB10 (unit +0x10), `releaseAndWakeProc` main+0x103DBE8
  - `InstParamPack` vtable GOT slot main+0x22645B8, `Buffer` clear main+0xC4ECEC, `SafeString` vtable GOT slot main+0x2264288, spawn heap owner GOT slot main+0x22645C8 (heap at +0x28)
- Status: ✅ verified in-game 2026-12-20 ([report](../test-reports/2026-12-20_161741-m1.md))
- How found: the hid imports' PLT stubs lead to the controller update. The wake step is what the game's own Epona code does after its request (main+0xA89F8..0xA8A94).
- Verified by: hook counted 26–30 calls per second on `MainThread`. `requestCreateActor("Item_Fruit_A")` from the hook, then `releaseAndWakeProc` once ready: an apple appeared next to Link. Without the wake step the unit was created but nothing appeared.
- Notes: `isProcReady` was already true on the frame after the request.

## 2026-12-20: how 1.0.0 calls requestCreateActor
- Value (1.0.0), as done by the game when it spawns `GameRomHorseEpona` (call at main+0xA8C94):
  - `InstParamPack` on the stack (0xD8 bytes): vtable `[main+0x22645B8] + 0x10`, proc pointer 0 at +0x8, `Buffer` at +0x10, cleared with main+0xC4ECEC
  - position: `Buffer::add(&pos, SafeString("@P"), 12, 4)`; the `SafeString` is vtable `[main+0x2264288] + 0x10` plus the `char*`
  - heap: `*(*[main+0x22645C8] + 0x28)`; map object null; lane 2
  - handle: `BaseProcHandle`, 0x10 bytes, zeroed: unit pointer at +0, failed flag at +0x8
- Status: ✅ used in-game 2026-12-20 (entry above)
- How found: static analysis, same method as the entry below. `PlayerShockWave` (call at main+0x29F60C) uses the same heap and lane.
- Notes: still needed is a game function that runs once per frame on the game's own thread, to spawn and move actors from. `PlayerInfo`'s two neighbours in main+0x709F64 are one-time setup, so they don't fit. Pick one by counting calls per second in a live run.

## 2026-12-20: M3 spawn functions on 1.0.0
- Value (1.0.0):
  - `ActorCreator::sInstance` main+0x232F788 (GOT slot main+0x22645C0)
  - `ActorCreator::requestCreateActor` main+0x105E400, `createActor` main+0x105E2BC, `createActor_` main+0x105E138, `eraseActor` main+0x105F140, `enableDistanceUnloadChecks` main+0x105F04C, `addScale(pack, float)` main+0x105F194
  - `InstParamPack::Buffer::add(data, name, size, type)` main+0xC4ED08, `Buffer::pop` main+0xC4EEB0
  - `BaseProcMgr::sInstance` main+0x232DB98, `BaseProcMgr::requestCreateProc` main+0x10409D4, `createProc` main+0x10409DC
  - Fields: `ActorCreator::mBlockSpawns` +0x59; `Actor::mCreator` +0x7B0
- Status: 🔍 found by reading the code, not yet called
- How found: static analysis of Lee's own 1.0.0 `main` (build ID 2094F152836683A3632C6153FD84AB80). The spawn key strings `"@P"`, `"@R"`, `"@M"` are nearly all passed to one function, `Buffer::add`, whose 0xC0-byte limit and key/type/payload writes match the decomp. The calls that follow lead to `requestCreateActor` (118 callers) and `createActor` (93 callers), whose call order, arguments and +0x59 check match `actActorCreator.cpp`. `"ArmorExtra"`, `"@S"` and `"=AT"` confirm the neighbours.
- Verified by: pending. First in-game use should be one spawn near Link.
- Notes: argument order in `requestCreateActor` is `(this, name, heap, handle, params, map_object, task_lane_id)`.

## 2026-12-20: 1.0.0 player offsets confirmed in the code
- Value (1.0.0): `PlayerInfo::mPlayerPos` +0x88; `Actor::mMtx` +0x398
- Status: 🔍 confirmed statically; the in-game check of the reader is still pending
- How found: the function that logs `"getPlayerPos"` (main+0x7AF038) returns `this + 0x88`. The function that applies spawn parameters to a new actor (main+0x105E558) starts by copying 0x30 bytes from `actor + 0x398`, the same matrix the scan found.
- Notes: so `+0x88` is right on 1.0.0 after all, although the scan reported no copy there.

## 2026-12-09: 1.0.0 player pointer found by the in-game scan
- Value (1.0.0): `PlayerInfo::sInstance` main+0x22B2C10; `PlayerInfo::mPlayerActor` +0x60; `Actor::mMtx` +0x398 (same field offsets as 1.6.0).
- Status: 🔍 found by scan, in `game_offsets.hpp`; awaiting the reader's in-game check
- How found: `find-link` scan on Ryujinx 1.1.1380, BotW 1.0.0 (build ID 2094F152836683A3632C6153FD84AB80). Result `kind=exact travel=396 rounds=4 candidates=1`; one chain only. Report: [2026-12-09_175730-scan.md](../test-reports/2026-12-09_175730-scan.md).
- Verified by: pending. The module logs `[albw] player pos (...)` every 5 s; it should track Link while running.
- Notes: `PlayerInfoPlayerPos=none`: the scan found no position copy at PlayerInfo `+0x88` on 1.0.0, so that comparison log may read garbage. Position before moving read (-1060, 250, 1830).

## 2026-11-12: in-game scan for the 1.0.0 player pointer
- Value (1.0.0): pending. The scan logs `[albw] scan RESULT: PlayerInfoInstance=0x... PlayerInfoPlayerActor=0x... ActorMtx=0x... PlayerInfoPlayerPos=...`.
- Status: ✅ run 2026-12-09, see the entry above
- How found: `client/source/program/game/player_scan.hpp` ([decision 0010](../decisions/0010-in-game-player-scan.md)). Searches main's writable data for global → object `+0x60` → actor `+0x398` transform (plus the `+0x88` copy). Falls back to nearby offsets if that fails. Picks the chain that moves 50+ units while you run.
- Verified by: not yet. Run `tools/windows/find-link.bat`; the report lands in `docs/test-reports/`. Then put the values in `game_offsets.hpp` and check them with [decomp-mapping.md](decomp-mapping.md)'s "How to verify in-game".
- Notes: `kind=exact+copy` means 1.0.0 uses 1.6.0's field offsets, so only the global moved. `shifted` means the fields moved too. `travel` is how far the chain moved during the scan.

## 2026-10-26: what 1.0.0 needs for M2
- Value (1.0.0): `PlayerInfo::sInstance` unknown; `PlayerInfo::mPlayerActor` +0x60 and `Actor::mMtx` +0x398 assumed from 1.5.0/1.6.0.
- Status: 🔍 candidate (fields), unknown (global)
- How found: the field offsets agree on 1.5.0 (decomp size check) and 1.6.0 (botw-save-state), so they likely hold on 1.0.0 too. The global moves with every build, so the 1.6.0 address can't be reused.
- Verified by: not yet. Needs Lee's 1.0.0 `main` in Ghidra (method in [finding-offsets.md §4](../finding-offsets.md#4-porting-known-160-values-to-100)), or a module-side scan (roadmap M2).
- Notes: 1.0.0 predates the DLC (1.3.0/1.4.0 added AI code and subsystems), so `Actor`'s layout is the main risk.

## 2026-10-26: no public 1.0.0 addresses
- Value: none
- Status: ❌ ruled out (as a source)
- How found: Pistonight/botw-symbols (`0abeaa5`, 2025-05-11) only has 1.5.0 and 1.6.0 listings (`listing_160.csv`, `toolkit_150/160.csv`, `symbols/150`, `symbols/160`). The decomp is 1.5.0 only. zeldamods.org's Executable page uses 1.5.0 addresses and says the 1.0.0 executable is stripped. Web searches for 1.0.0 offsets/pointer chains found nothing usable.
- Verified by: n/a
- Notes: don't spend more time searching; port from our own dump instead.

## 2026-10-26: 1.0.0 build ID
- Value: main NSO build ID `2094F152836683A3632C6153FD84AB80` (1.6.0: `8E9978D50BDD20B4C8395A106C27FFDE`)
- Status: 🔍 candidate (in use by the startup version check, `game/build_id.hpp`)
- How found: zeldamods.org/wiki/Versions, Switch table.
- Verified by: not yet. The first in-game run logs `[albw] game version ... (build id ...)`; if it says "not 1.0.0" on Lee's base game, the ID or the note search is wrong.
- Notes: the module finds it as the `NT_GNU_BUILD_ID` ELF note in main's `.rodata`, the same bytes the NSO header carries.

## 2026-10-05: M3 spawn functions (1.5.0 only)
- Value: 1.5.0 `ActorCreator::requestCreateActor` main+0x11DC7A4, `createActor` main+0x11DC668, `createInstance` main+0x11DBAE4, `eraseActor` main+0x11DD57C, `InstParamPack::Buffer::add` main+0xDCA2D4. 1.6.0: unknown.
- Status: 🔍 candidate (needs porting to 1.6.0)
- How found: decomp `data/uking_functions.csv` (zeldaret/botw `b9c6e58`). Details and porting method: [decomp-mapping.md](decomp-mapping.md#milestone-3-spawning-stand-in-actors-150-only-so-far).
- Verified by: not yet.
- Notes: position/rotation are passed as `@P`/`@R` entries in an `InstParamPack`.

## 2026-10-05: player position via PlayerInfo singleton (no hook needed?)
- Value (1.6.0): `PlayerInfo::sInstance` main+0x2CA1140; `PlayerInfo::mPlayerActor` field +0x60; `Actor::mMtx` field +0x398, so X/Y/Z at actor +0x3A4 / +0x3B4 / +0x3C4. Also `PlayerInfo::mPlayerPos` at +0x88.
- Status: 🔍 candidate
- How found: struct layout from the decomp (1.5.0, size check 0x3B0 matches); 1.6.0 global from Pistonight/botw-symbols `listing_160.csv` (`e5f3b54`); the full chain `[main+0x2CA1140]+0x60 → +0x398` is used as the "main position matrix" by Pistonight/botw-save-state (`cff5bf2`), a working 1.6.0 mod. Full write-up: [decomp-mapping.md](decomp-mapping.md).
- Verified by: not yet. Steps in decomp-mapping.md, "How to verify in-game".
- Notes: **In code since the feature/player-position PR** (`game_offsets.hpp`, decision 0007) but still unverified. The module logs `[albw] player pos (...) | PlayerInfo pos (...)` every 5 s; compare it with Cheat Engine or with where Link is. 1.5.0 address of the global is main+0x25CDB60 (decomp `data_symbols.csv`). Reading this from the network thread would replace the planned player-update hook; needs a decision record (supersedes part of 0004) when implemented. Watch for a stale `mPlayerActor` during loads.

