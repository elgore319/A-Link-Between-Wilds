#pragma once

#include <common.hpp>

/*
 * Offsets into BotW's main executable, Switch version 1.0.0 (no update;
 * build ID 2094F152836683A3632C6153FD84AB80, decision 0009). They are only
 * used when game_version.cpp confirms that build at startup.
 *
 * All values are offsets from the start of the main module (what Ghidra shows
 * as the address minus the image base), NOT raw addresses from Cheat Engine,
 * which change every launch. docs/finding-offsets.md walks through finding them.
 *
 * Anything left at 0 is "not found yet" and the code that needs it stays off.
 */
namespace albw::game::offsets {

    /* A function that runs once per frame with the player object in x0, e.g. the
       player actor's update/calc function. Hooked inline (we only read
       registers, the game's code runs untouched). */
    constexpr uintptr_t PlayerUpdate = 0;

    /* Field offsets inside the player object passed in x0 above. */
    /* Separate offsets on purpose: BotW actors keep their transform in a 3x4
       matrix, where X/Y/Z are the last column (not next to each other). */
    constexpr uintptr_t PlayerPosX = 0;   /* float */
    constexpr uintptr_t PlayerPosY = 0;   /* float */
    constexpr uintptr_t PlayerPosZ = 0;   /* float */
    constexpr uintptr_t PlayerRotY = 0;   /* float, radians; optional for now */

    /* ---- Player via the PlayerInfo singleton (no hook needed) ----------------
     * Chain: [main + PlayerInfoInstance] -> PlayerInfo
     *        [PlayerInfo + PlayerInfoPlayerActor] -> player Actor
     *        Actor + ActorMtx -> sead::Matrix34f (translation in column 3)
     * 1.0.0 values from the in-game player scan (decision 0010, 2026-12-09,
     * docs/test-reports/2026-12-09_175730-scan.md): the global differs from
     * 1.6.0, the two field offsets are the same. Background on the chain:
     * docs/research/decomp-mapping.md; log changes in offsets-log.md. */

    /* ksys::act::PlayerInfo::sInstance on 1.0.0 (1.6.0: 0x2CA1140, 1.5.0: 0x25CDB60). */
    constexpr uintptr_t PlayerInfoInstance = 0x22B2C10;
    /* PlayerInfo::mPlayerActor (PlayerBase*), null when there's no player. */
    constexpr uintptr_t PlayerInfoPlayerActor = 0x60;
    /* PlayerInfo::mPlayerPos (Vector3f), confirmed in 1.0.0's getPlayerPos (main+0x7AF038).
       Logged for comparison only for now. */
    constexpr uintptr_t PlayerInfoPlayerPos = 0x88;
    /* ksys::act::Actor::mMtx (sead::Matrix34f, 0x30 bytes). */
    constexpr uintptr_t ActorMtx = 0x398;

    /* ---- Spawning actors (milestone 3) ---------------------------------------
     * Found by static analysis of 1.0.0 and not called yet; see offsets-log.md. */

    /* ksys::act::ActorCreator::sInstance (pointer). */
    constexpr uintptr_t ActorCreatorInstance = 0x232F788;
    /* bool requestCreateActor(this, const char* name, sead::Heap*, BaseProcHandle*,
                               InstParamPack*, map::Object*, int task_lane_id) */
    constexpr uintptr_t ActorCreatorRequestCreateActor = 0x105E400;
    /* ActorCreator::mBlockSpawns (bool): spawn requests fail while it's set. */
    constexpr uintptr_t ActorCreatorBlockSpawns = 0x59;
    /* void InstParamPack::Buffer::add(this, const void*, const sead::SafeString&, s32, EntryType) */
    constexpr uintptr_t InstParamPackBufferAdd = 0xC4ED08;

    /* BaseProcHandle, after a request: the game's Epona code waits until
       isProcReady (unit state 2), then calls releaseAndWakeProc so the actor
       starts running. Without that the actor is created but stays asleep. */
    constexpr uintptr_t BaseProcHandleIsProcReady = 0x103D888;
    constexpr uintptr_t BaseProcHandleGetProc = 0x103DB10;
    constexpr uintptr_t BaseProcHandleReleaseAndWakeProc = 0x103DBE8;

    /* Moving an actor. Its Actor::mMtx is rewritten from its main rigid body
       every frame (follow test 2026-12-21: writes to mMtx alone are undone),
       so move the body: Actor::mMainBody, then phys::RigidBody::setTransform
       (this, const Matrix34f&, bool propagate). setTransform checks the 12
       floats for NaN, then calls MotionAccessor (RigidBody +0xB8) vtable slot 2. */
    constexpr uintptr_t ActorMainBody = 0x190;
    constexpr uintptr_t RigidBodySetTransform = 0xE10248;
    /* NPCs, animals and enemies are moved by a phys::CharacterController
       instead (follow test 2: moving their main body did nothing).
       Actor::getCharacterController: [actor+0x578 (mPhysics)] +0x80, or null.
       CharacterController::setTransform(this, const Matrix34f&): moves its
       body (+0x8, or +0x298 when fixed) via RigidBody::setTransform; found as
       the caller of it right after CharacterController::setPosition
       (main+0xDE1260), with 30 callers that all get the controller first. */
    constexpr uintptr_t ActorGetCharacterController = 0x1059788;
    constexpr uintptr_t CharacterControllerSetTransform = 0xDE12F4;
    /* BaseProc::deleteLater(this, DeleteReason): asks the game to delete an
       actor at the next safe point. 1.5.0 0x71011b9da4 shifted by the
       isProcReady difference lands next to it; matched by shape (state == 3
       check, two name reads, isHighPriorityThread, lock at mgr+0xB8,
       setProcFlag, then onDeleteRequested_ at vtable +0x58). 122 callers. */
    constexpr uintptr_t BaseProcDeleteLater = 0x103BC3C;

    /* Animations ("AS"). Actor::mASList at +0x560 (decomp 1.5.0 layout).
       ASList::setASByName(this, const SafeString& name, int slot, int index,
       bool, float, float) main+0xFD8FC8 (211 callers): most pass slot 0,
       index 0, true, -1, -1 with names such as "Wait" and "Walk". It looks the
       name up (main+0xFD8A40) and applies it (main+0xFD8D64); an unknown name
       does nothing. The AI actions' own "change AS" helper (main+0x1044484)
       first gets the slot's current AS name with main+0xFDA4D4
       (this, slot, index) -> SafeString*, and skips the call if it matches,
       so setting the same AS again would restart it. */
    constexpr uintptr_t ActorASList = 0x560;
    constexpr uintptr_t ASListSetASByName = 0xFD8FC8;
    constexpr uintptr_t ASListGetASName = 0xFDA4D4;

    /* Plumbing for the spawn recipe, from the game's own Epona spawn (main+0xA8C10..0xA8C94). */
    /* GOT slot holding InstParamPack's vtable symbol (the vtable pointer is that + 0x10). */
    constexpr uintptr_t InstParamPackVtableGot = 0x22645B8;
    /* InstParamPack::Buffer clear (memset of 0xC4 bytes). */
    constexpr uintptr_t InstParamPackBufferClear = 0xC4ECEC;
    /* GOT slot holding sead::SafeString's vtable symbol (+ 0x10 as above). */
    constexpr uintptr_t SafeStringVtableGot = 0x2264288;
    /* GOT slot of the object whose +0x28 is the heap spawned actors use. */
    constexpr uintptr_t SpawnHeapOwnerGot = 0x22645C8;

    /* ---- Once-per-frame game function (milestone 3) --------------------------
     * The controller device's calc (sead NinJoyNpadDevice-style): the only
     * caller in main of all five nn::hid::GetNpadState overloads, reached
     * through its vtable (slot at main+0x1962728). Controllers are read once
     * per frame, so this should be too; the frame probe checks.
     * (main+0xA3083C, tried first, is the method before it: never called.) */
    constexpr uintptr_t FrameCalc = 0xA30964;

    inline constexpr bool HavePlayerPointerChain() { return PlayerInfoInstance != 0; }

    inline constexpr bool HavePlayerHook() { return PlayerUpdate != 0; }
    inline constexpr bool HavePlayerFields() { return PlayerPosX != 0; }
}
