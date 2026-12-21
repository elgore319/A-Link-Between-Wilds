#pragma once

#include <cstdint>

namespace albw::game {

    /*
     * Spawning an actor on 1.0.0, the way the game's own code does it
     * (offsets-log 2026-12-20). Call everything here from the game's main
     * thread, i.e. from the frame hook (frame_probe.hpp).
     *
     *   1. Request(name, pos): ActorCreator::requestCreateActor with an "@P"
     *      position parameter.
     *   2. Poll() every frame: once BaseProcHandle::isProcReady, it calls
     *      releaseAndWakeProc and keeps the actor pointer.
     */
    class ActorSpawn {
    public:
        enum class State : int { Idle, Requested, Ready, Refused, Blocked, NoCreator, Failed };

        /* Starts a request. False if the game refused it (see state()). */
        bool Request(const char* name, const float pos[3]);
        /* Advances a pending request; true once the actor exists and is awake. */
        bool Poll();

        State state() const { return m_state; }
        const char* StateName() const;
        uintptr_t actor() const { return m_actor; }
        /* Forget the actor (it isn't deleted; the game unloads it itself). */
        void Reset();

    private:
        alignas(16) uint8_t m_handle[0x10] = {};   /* BaseProcHandle: unit*, failed flag at +8 */
        uintptr_t m_actor = 0;
        State m_state = State::Idle;
    };

    /* Actor::mMtx access, checked against the memory map. Yaw as in
       PlayerSample: forward is (sin yaw, 0, cos yaw). */
    bool ReadActorTransform(uintptr_t actor, float pos[3], float* yaw);
    /* Writes mMtx and, if the actor has one, moves its main rigid body. */
    bool WriteActorTransform(uintptr_t actor, const float pos[3], float yaw);
    /* Asks the game to delete the actor (BaseProc::deleteLater). Main thread only. */
    bool DeleteActor(uintptr_t actor);

    /* The animation (AS) playing on `slot`, or nullptr. Link's model has two
       body slots: 0 moves the legs and root, 1 the body from the spine up. */
    const char* GetActorAS(uintptr_t actor, int slot = 0);
    /* Plays `name` on `slot` (restarting it if it's already playing). Main
       thread only. False if the actor has no AS list or not that many slots
       (an unknown name is ignored by the game). */
    bool SetActorAS(uintptr_t actor, const char* name, int slot = 0);
}
