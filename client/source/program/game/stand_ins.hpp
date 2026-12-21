#pragma once

namespace albw::game {

    /*
     * Milestone 3: one stand-in character per other player (decision 0013).
     *
     * StepStandIns() runs every frame on the game's main thread, from the
     * frame hook. For each other player the network thread has a pose for,
     * it spawns config::StandInActor near them (ActorSpawn), then moves it to
     * their smoothed pose every frame (WriteActorTransform).
     *
     * When the world reloads (loading screens, warps), the game destroys all
     * actors, ours included, so the stand-ins are forgotten and spawned again.
     */
    void StepStandIns();

    /* Status line for each stand-in; called from the network thread's log. */
    void LogStandIns();
}
