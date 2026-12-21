#include "stand_ins.hpp"

#include "lib.hpp"
#include "program/albw_config.hpp"
#include "program/loggers.hpp"
#include "program/game/actor_spawn.hpp"
#include "program/game/player_reader.hpp"
#include "program/net/client.hpp"
#include "albw_protocol.h"

namespace albw::game {

    namespace {
        /* Frames to wait after Link appears (or the world reloads) before
           spawning, so the area has finished loading. ~10 s at 30 fps. */
        constexpr unsigned SettleFrames = 300;
        /* Don't move a stand-in to a spot this far from Link (game units,
           about metres): that area may not be loaded around us. */
        constexpr float MaxDistance = 400.0f;
        /* Remove a stand-in once its player is this far away; it's spawned
           again when they come back within MaxDistance. */
        constexpr float RemoveDistance = MaxDistance * 1.5f;
        /* After a refused or failed spawn, wait this long before trying again. */
        constexpr unsigned RetryFrames = 300;

        struct StandIn {
            ActorSpawn spawn;
            uintptr_t vtable = 0;    /* the actor's vtable at spawn; checked before each write */
            unsigned retry_wait = 0;
            float last[3] = {};
            bool following = false;  /* written this frame */
            bool far = false;        /* skipped this frame: too far from Link */
            bool has_last = false;   /* `last` holds a position we wrote */
            float speed = 0;         /* smoothed horizontal speed, units per frame */
            const char* anim = "";   /* the animation we last asked for */
            unsigned frames = 0;     /* frames moved since it spawned */
        };

        StandIn s_stand_ins[ALBW_MAX_PLAYERS];
        uintptr_t s_player_actor = 0;
        unsigned s_settle = 0;

        void ForgetAll() {
            for (StandIn& s : s_stand_ins) {
                s.spawn.Reset();
                s.speed = 0;
                s.has_last = false;
                s.vtable = 0;
                s.frames = 0;
                s.anim = "";
                s.retry_wait = 0;
                s.following = false;
            }
        }

        /* The actor is still ours if its memory is readable and still has the
           vtable it had at spawn. Not proof (freed memory can keep it), but
           world reloads, the usual way actors die, are caught before this. */
        bool StillAlive(const StandIn& s) {
            const uintptr_t a = s.spawn.actor();
            if (a == 0 || !IsReadable(a, 0x400))
                return false;
            uintptr_t vt;
            __builtin_memcpy(&vt, reinterpret_cast<const void*>(a), sizeof(vt));
            return vt == s.vtable;
        }
    }

    void StepStandIns() {
        PlayerSample me;
        const uintptr_t player_actor = ReadPlayerActor();
        if (!ReadPlayerInWorld(me) || player_actor != s_player_actor) {
            /* Title screen, loading, or a new world: every actor is gone. */
            if (player_actor != s_player_actor)
                ForgetAll();
            s_player_actor = player_actor;
            s_settle = 0;
            return;
        }
        if (s_settle < SettleFrames) {
            s_settle++;
            return;
        }

        auto& client = net::GetClient();
        const int my_id = client.GetMyId();
        bool requested_this_frame = false;

        for (int id = 0; id < ALBW_MAX_PLAYERS; id++) {
            StandIn& s = s_stand_ins[id];
            s.following = false;
            s.far = false;
            if (id == my_id)
                continue;
            net::RemotePose pose;
            const bool have_pose = client.GetRemotePose(id, pose);

            switch (s.spawn.state()) {
                case ActorSpawn::State::Idle: {
                    if (!have_pose || requested_this_frame)
                        break;
                    const float dx = pose.pos[0] - me.pos[0], dz = pose.pos[2] - me.pos[2];
                    if (dx * dx + dz * dz > MaxDistance * MaxDistance)
                        break;   /* spawn once they're near enough to be loaded */
                    requested_this_frame = true;
                    float at[3] = {pose.pos[0], pose.pos[1] + 0.5f, pose.pos[2]};
                    s.spawn.Request(config::StandInActor, at);
                    break;
                }
                case ActorSpawn::State::Requested:
                    if (s.spawn.Poll()) {
                        __builtin_memcpy(&s.vtable, reinterpret_cast<const void*>(s.spawn.actor()), sizeof(s.vtable));
                        {
                            const char* as = GetActorAS(s.spawn.actor());
                            Logging.Log("[albw] stand-in for player %d spawned (actor 0x%lx), playing '%s'", id,
                                        s.spawn.actor(), as ? as : "?");
                        }
                    }
                    break;
                case ActorSpawn::State::Ready: {
                    if (!StillAlive(s)) {
                        Logging.Log("[albw] stand-in for player %d is gone, will respawn", id);
                        s.spawn.Reset();
                        s.speed = 0;
                        s.has_last = false;
                        s.frames = 0;
                        s.anim = "";
                        break;
                    }
                    const float dx = pose.pos[0] - me.pos[0], dz = pose.pos[2] - me.pos[2];
                    const bool gone = !have_pose ||
                                      dx * dx + dz * dz > RemoveDistance * RemoveDistance;
                    if (gone) {
                        /* They left the session, or went far away. */
                        Logging.Log("[albw] removing stand-in for player %d (%s)", id,
                                    have_pose ? "far away" : "left");
                        DeleteActor(s.spawn.actor());
                        s.spawn.Reset();
                        s.speed = 0;
                        s.has_last = false;
                        s.frames = 0;
                        s.anim = "";
                        break;
                    }
                    if (dx * dx + dz * dz > MaxDistance * MaxDistance) {
                        s.far = true;
                        break;
                    }
                    if (s.has_last) {
                        const float mx = pose.pos[0] - s.last[0], mz = pose.pos[2] - s.last[2];
                        const float step = __builtin_sqrtf(mx * mx + mz * mz);
                        s.speed += (step - s.speed) * 0.2f;   /* ~5 frame smoothing */
                    }
                    if (WriteActorTransform(s.spawn.actor(), pose.pos, pose.yaw)) {
                        __builtin_memcpy(s.last, pose.pos, sizeof(s.last));
                        s.has_last = true;
                        s.following = true;
                    }
                    if constexpr (config::AnimateStandIns) {
                        /* Speeds per frame at ~30 fps: Link walks ~0.1-0.15, runs ~0.25. */
                        const char* want = s.speed < config::StandInWalkSpeed ? config::StandInIdleAS
                                         : s.speed < config::StandInRunSpeed  ? config::StandInWalkAS
                                                                              : config::StandInRunAS;
                        /* Both body slots, started together so legs and arms
                           stay in step: slot 1 left empty keeps the upper body in
                           its bind pose (a T-pose, seen 2026-12-21). Wait a few
                           frames after the spawn for the model to settle. */
                        const char* up = GetActorAS(s.spawn.actor(), 1);
                        if (++s.frames >= 6 && (__builtin_strcmp(want, s.anim) != 0 || up == nullptr ||
                                                __builtin_strcmp(up, want) != 0)) {
                            SetActorAS(s.spawn.actor(), want, 0);
                            SetActorAS(s.spawn.actor(), want, 1);
                            s.anim = want;
                        }
                    }
                    break;
                }
                default:
                    /* Refused / Blocked / NoCreator / Failed: try again later. */
                    if (++s.retry_wait >= RetryFrames) {
                        s.retry_wait = 0;
                        s.spawn.Reset();
                    }
                    break;
            }
        }
    }

    void LogStandIns() {
        const int my_id = net::GetClient().GetMyId();
        for (int id = 0; id < ALBW_MAX_PLAYERS; id++) {
            const StandIn& s = s_stand_ins[id];
            if (id == my_id || s.spawn.state() == ActorSpawn::State::Idle)
                continue;
            const bool ready = s.spawn.state() == ActorSpawn::State::Ready;
            const char* playing = ready ? GetActorAS(s.spawn.actor(), 0) : nullptr;
            const char* upper = ready ? GetActorAS(s.spawn.actor(), 1) : nullptr;
            Logging.Log("[albw] stand-in for player %d: %s, actor 0x%lx, last at (%.1f, %.1f, %.1f), "
                        "speed %.3f/frame, asked '%s', playing '%s' / '%s'%s",
                        id, s.spawn.StateName(), s.spawn.actor(), s.last[0], s.last[1], s.last[2],
                        s.speed, s.anim, playing ? playing : "?", upper ? upper : "?",
                        s.far ? ", too far to move" : (s.following ? "" : ", not moving"));
        }
    }
}
