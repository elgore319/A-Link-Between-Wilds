#pragma once

#include <cstddef>
#include <cstdint>
#include "program/game/player_math.hpp"

namespace albw::game {

    /*
     * Reads the local player's transform by following the PlayerInfo pointer
     * chain in game_offsets.hpp. Safe to call from any thread at any time:
     * every pointer is checked against the process's memory map before it is
     * dereferenced, and the result is sanity-checked (SampleFromMtx34).
     *
     * Returns false when there is no usable player: title screen, loading,
     * or the chain being wrong. A pointer to unmapped memory is caught before
     * it's read; a pointer into reused-but-mapped memory gives garbage, which
     * the sanity checks are there to reject.
     */
    bool ReadPlayer(PlayerSample& out);

    /* True if [addr, addr + size) is mapped and readable (svcQueryMemory). */
    bool IsReadable(uintptr_t addr, size_t size);

    /* ReadPlayer, but false on the title screen too (its placeholder player
       has PlayerInfo::mPlayerPos still at zero). */
    bool ReadPlayerInWorld(PlayerSample& out);

    /* The player actor's address, or 0. It changes when the game reloads the
       world (loading screens), which destroys every other actor too. */
    uintptr_t ReadPlayerActor();

    /* For verification logs: PlayerInfo::mPlayerPos, or false if unreadable. */
    bool ReadPlayerInfoPos(float out[3]);
}
