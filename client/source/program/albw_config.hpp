#pragma once

/*
 * A Link Between Wilds - client settings.
 *
 * Server address, port and player name are read at startup from
 * sd:/albw/config.ini (see docs/configuration.md). The values here are the
 * built-in defaults, used when that file is missing or a line in it is invalid.
 * Everything else in this file is compiled in.
 */

#include "albw_protocol.h"

namespace albw::config {

    /* ---- Defaults, overridable from config.ini ------------------------------ */

    /* IPv4 address of the machine running server/albw_server.py.
       When the server runs on the same PC as Ryujinx, 127.0.0.1 works.
       config.ini key: server_ip */
    constexpr const char ServerIp[] = "127.0.0.1";

    /* Must match the server's --port. config.ini key: server_port */
    constexpr unsigned short ServerPort = ALBW_DEFAULT_PORT;

    /* Shown to other players. Up to 16 bytes. config.ini key: player_name */
    constexpr const char PlayerName[] = "Link";

    /* ---- Build-time only ----------------------------------------------------- */

    /* Read sd:/albw/config.ini at startup. Set to false to build a module that
       never touches the filesystem (it then also doesn't link against nn::fs),
       e.g. if MountSdCardForDebug turns out to be missing or blocked. */
    constexpr bool UseConfigFile = true;

    /* How often to send our state, in packets per second. */
    constexpr int SendRateHz = 20;

    /* Search the game's memory for the pointer to Link's position and log what
       it finds (game/player_scan.hpp, decision 0010). Read-only. Turn off once
       the 1.0.0 offsets are in game_offsets.hpp. Off: they are (scan run 2026-12-09). */
    constexpr bool RunPlayerScan = false;
    /* Read the player's position from game memory via the PlayerInfo pointer
       chain (game_offsets.hpp, decision 0007). Set to false to go back to the
       test pattern if the chain turns out to be wrong. */
    constexpr bool ReadPlayerFromMemory = true;

    /* Hook a once-per-frame game function and log its call rate and thread
       (game/frame_probe.hpp). Needed for milestone 3, to spawn and move the
       other players' stand-ins from the game's own thread. 1.0.0 only. */
    constexpr bool RunFrameProbe = true;
    /* Show each other player as a stand-in character that follows their
       smoothed position (game/stand_ins.hpp). Needs RunFrameProbe. */
    constexpr bool ShowRemotePlayers = true;
    /* The stand-in: a second Link (decision 0014). Dm_AlbwLink isn't in the
       game: tools/link_actor/build_link_actor.py makes it from the player's
       own game files, as a RomFS mod. Without it, spawning fails and the log
       says so. */
    constexpr const char StandInActor[] = "Dm_AlbwLink";
    /* Play idle / walk / run animations by the stand-in's speed (horizontal
       units per frame, smoothed). The names are Dm_AlbwLink's own AS list
       (tools/link_actor/build_link_actor.py CLIPS). */
    constexpr bool AnimateStandIns = true;
    constexpr float StandInWalkSpeed = 0.03f;
    constexpr float StandInRunSpeed = 0.22f;
    constexpr const char StandInIdleAS[] = "Wait";
    constexpr const char StandInWalkAS[] = "Walk";
    constexpr const char StandInRunAS[] = "Run";

    /* Test build only: spawn each of FollowTestActors in a row in front of
       Link, about 20 s after he appears, and keep moving them with him by
       writing their transform every frame. Logs how much the game moves each
       one between frames, to pick an actor that can stand in for a player.
       (Run 2026-12-20: a single Item_Fruit_A spawned beside Link.) */
    constexpr bool RunFollowTest = false;
    constexpr const char* const FollowTestActors[] = {
        "Item_Fruit_A",        /* apple: physics item, known to spawn */
        "Npc_Road_001",        /* travelling Hylian NPC */
        "Npc_TripMaster_00",   /* Beedle */
        "Animal_Kokko_B",      /* cucco */
    };

    /* While game offsets aren't filled in yet (see game_offsets.hpp), send a fake
       player walking in a circle so the network path can be tested end to end. */
    constexpr bool SendTestPatternWithoutOffsets = true;
}
