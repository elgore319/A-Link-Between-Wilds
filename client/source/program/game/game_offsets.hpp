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

    inline constexpr bool HavePlayerPointerChain() { return PlayerInfoInstance != 0; }

    inline constexpr bool HavePlayerHook() { return PlayerUpdate != 0; }
    inline constexpr bool HavePlayerFields() { return PlayerPosX != 0; }
}
