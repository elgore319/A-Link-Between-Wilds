#pragma once

namespace albw::game {

    /*
     * Milestone 3 groundwork (roadmap M3, offsets-log 2026-12-20).
     *
     * Hooks a game function that should run once per frame on the game's own
     * thread (the controller device's calc, main+0xA3083C on 1.0.0) and counts
     * its calls, so a live run shows its rate and which thread runs it.
     * With albw::config::TrySpawnTest set, it also spawns one actor near Link
     * once, from that hook, to try the ActorCreator recipe in offsets-log.md.
     */
    void InstallFrameHook();

    /* Called from the network thread's status log: rate, thread, spawn result. */
    void LogFrameProbe();
}
