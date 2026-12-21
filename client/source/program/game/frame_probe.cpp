#include "frame_probe.hpp"

#include "lib.hpp"
#include "program/albw_config.hpp"
#include "program/loggers.hpp"
#include "program/game/actor_spawn.hpp"
#include "program/game/game_offsets.hpp"
#include "program/game/player_reader.hpp"
#include "program/game/symbols.hpp"
#include <nn/os.hpp>
#include <atomic>
#include <cmath>

namespace albw::game {

    namespace {
        std::atomic<u32> s_calls{0};
        std::atomic<const char*> s_thread{nullptr};
        u32 s_last_calls = 0;
        u64 s_last_tick = 0;

        using GetCurrentThreadFn = void* (*)();
        using GetThreadNameFn = const char* (*)(const void*);
        GetCurrentThreadFn s_get_thread = nullptr;
        GetThreadNameFn s_get_name = nullptr;

        /* ---- follow test ----------------------------------------------------
         * Spawns each of config::FollowTestActors in a row in front of Link and,
         * every frame, writes its Actor::mMtx so it keeps that spot as Link
         * moves. Before each write it reads the matrix back: if the game moved
         * the actor since our last write (physics, AI), that shows as drift.
         * The point is to find a stand-in actor we can move by writing mMtx. */
        constexpr int SlotCount = sizeof(config::FollowTestActors) / sizeof(config::FollowTestActors[0]);
        struct Slot {
            ActorSpawn spawn;
            float last[3] = {};
            bool have_last = false;
            /* drift since the last status line */
            float drift_max = 0, drift_sum = 0;
            u32 drift_n = 0, write_fail = 0;
        };
        Slot s_slots[SlotCount];
        u32 s_player_frames = 0;

        /* Spot for slot i: a row 5 units ahead of Link, 2.5 apart, facing his way. */
        void SlotTarget(int i, const PlayerSample& me, float out[3]) {
            const float side = (static_cast<float>(i) - (SlotCount - 1) * 0.5f) * 2.5f;
            const float ahead = 5.0f;
            const float s = std::sin(me.yaw), c = std::cos(me.yaw);
            /* forward (s, 0, c), right (c, 0, -s) */
            out[0] = me.pos[0] + s * ahead + c * side;
            out[1] = me.pos[1];
            out[2] = me.pos[2] + c * ahead - s * side;
        }

        bool LinkInWorld(PlayerSample& me) {
            /* On the title screen the chain points at a placeholder while
               PlayerInfo::mPlayerPos is still zero (run 2026-12-20). */
            float info_pos[3];
            return ReadPlayer(me) && ReadPlayerInfoPos(info_pos) &&
                   !(info_pos[0] == 0.0f && info_pos[1] == 0.0f && info_pos[2] == 0.0f);
        }

        void StepFollowTest() {
            PlayerSample me;
            if (!LinkInWorld(me)) {
                s_player_frames = 0;
                return;
            }
            /* Wait ~20 s after Link appears so the world has finished loading. */
            if (++s_player_frames < 600)
                return;

            bool requested_this_frame = false;
            for (int i = 0; i < SlotCount; i++) {
                Slot& slot = s_slots[i];
                float target[3];
                SlotTarget(i, me, target);
                switch (slot.spawn.state()) {
                    case ActorSpawn::State::Idle:
                        /* One request per frame, like the game's own spawners. */
                        if (!requested_this_frame) {
                            requested_this_frame = true;
                            target[1] += 1.0f;
                            slot.spawn.Request(config::FollowTestActors[i], target);
                        }
                        break;
                    case ActorSpawn::State::Requested:
                        slot.spawn.Poll();
                        break;
                    case ActorSpawn::State::Ready: {
                        float now[3];
                        if (!ReadActorTransform(slot.spawn.actor(), now, nullptr)) {
                            slot.write_fail++;
                            break;
                        }
                        if (slot.have_last) {
                            const float dx = now[0] - slot.last[0], dy = now[1] - slot.last[1], dz = now[2] - slot.last[2];
                            const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
                            slot.drift_sum += d;
                            slot.drift_n++;
                            if (d > slot.drift_max) slot.drift_max = d;
                        }
                        if (WriteActorTransform(slot.spawn.actor(), target, me.yaw)) {
                            __builtin_memcpy(slot.last, target, sizeof(target));
                            slot.have_last = true;
                        } else {
                            slot.write_fail++;
                        }
                        break;
                    }
                    default:
                        break;
                }
            }
        }
    }

    HOOK_DEFINE_INLINE(FrameHook) {
        static void Callback(exl::hook::InlineCtx*) {
            s_calls.fetch_add(1, std::memory_order_relaxed);
            if (s_get_thread && s_get_name && s_thread.load(std::memory_order_relaxed) == nullptr)
                s_thread = s_get_name(s_get_thread());
            if constexpr (config::RunFollowTest)
                StepFollowTest();
        }
    };

    void InstallFrameHook() {
        using exl::util::ModuleIndex;
        s_get_thread = reinterpret_cast<GetCurrentThreadFn>(FindExport(ModuleIndex::Sdk, "nnosGetCurrentThread"));
        s_get_name = reinterpret_cast<GetThreadNameFn>(FindExport(ModuleIndex::Sdk, "nnosGetThreadNamePointer"));
        FrameHook::InstallAtOffset(offsets::FrameCalc);
        Logging.Log("[albw] frame hook installed at main+0x%lx", offsets::FrameCalc);
    }

    void LogFrameProbe() {
        const u32 calls = s_calls.load(std::memory_order_relaxed);
        const u64 tick = static_cast<u64>(nn::os::GetSystemTick().GetInt64Value());
        if (s_last_tick != 0) {
            const double secs = static_cast<double>(tick - s_last_tick) / 19200000.0;
            const char* name = s_thread.load(std::memory_order_relaxed);
            Logging.Log("[albw] frame hook: %u calls in %.1f s (%.1f per s) on thread '%s'",
                        calls - s_last_calls, secs, secs > 0 ? (calls - s_last_calls) / secs : 0.0,
                        name ? name : "?");
        }
        s_last_calls = calls;
        s_last_tick = tick;

        if constexpr (config::RunFollowTest) {
            /* Read without locking: these are diagnostics, a torn value is fine. */
            for (int i = 0; i < SlotCount; i++) {
                Slot& slot = s_slots[i];
                float pos[3] = {};
                const bool have = slot.spawn.actor() && ReadActorTransform(slot.spawn.actor(), pos, nullptr);
                Logging.Log("[albw] follow test %d '%s': %s, actor 0x%lx at (%.1f, %.1f, %.1f)%s, "
                            "drift avg %.3f max %.3f over %u frames, %u failed writes",
                            i, config::FollowTestActors[i], slot.spawn.StateName(), slot.spawn.actor(),
                            pos[0], pos[1], pos[2], have ? "" : " (unreadable)",
                            slot.drift_n ? slot.drift_sum / slot.drift_n : 0.0f, slot.drift_max,
                            slot.drift_n, slot.write_fail);
                slot.drift_sum = 0;
                slot.drift_max = 0;
                slot.drift_n = 0;
            }
        }
    }
}
