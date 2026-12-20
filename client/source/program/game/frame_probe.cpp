#include "frame_probe.hpp"

#include "lib.hpp"
#include "lib/util/modules.hpp"
#include "program/albw_config.hpp"
#include "program/loggers.hpp"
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

        /* ---- one-shot spawn test ------------------------------------------- */
        enum class SpawnState : int { Waiting, Requested, Refused, Blocked, NoCreator, Woken, Failed };
        std::atomic<int> s_spawn_state{static_cast<int>(SpawnState::Waiting)};
        u32 s_player_frames = 0;
        float s_spawn_pos[3] = {};
        alignas(16) u8 s_handle[0x10] = {};   /* BaseProcHandle: unit*, failed flag at +8 */
        uintptr_t s_proc = 0;
        u32 s_wait_frames = 0;

        /* After the request: wait for the unit to be ready, then wake the actor. */
        void FinishSpawn() {
            using namespace offsets;
            auto fn = [](uintptr_t off) { return exl::util::modules::GetTargetOffset(off); };
            if (s_handle[8] != 0) {
                s_spawn_state = static_cast<int>(SpawnState::Failed);
                return;
            }
            if (!reinterpret_cast<bool (*)(void*)>(fn(BaseProcHandleIsProcReady))(s_handle)) {
                ++s_wait_frames;
                return;
            }
            s_proc = reinterpret_cast<uintptr_t (*)(void*)>(fn(BaseProcHandleGetProc))(s_handle);
            reinterpret_cast<void (*)(void*)>(fn(BaseProcHandleReleaseAndWakeProc))(s_handle);
            s_spawn_state = static_cast<int>(SpawnState::Woken);
        }

        template<typename T> T At(uintptr_t main_offset) {
            return *reinterpret_cast<T*>(exl::util::modules::GetTargetOffset(main_offset));
        }

        void TrySpawn() {
            using namespace offsets;
            PlayerSample me;
            /* On the title screen the chain points at a placeholder while
               PlayerInfo::mPlayerPos is still zero (run 2026-12-20). */
            float info_pos[3];
            if (!ReadPlayer(me) || !ReadPlayerInfoPos(info_pos) ||
                (info_pos[0] == 0.0f && info_pos[1] == 0.0f && info_pos[2] == 0.0f)) {
                s_player_frames = 0;
                return;
            }
            /* Wait ~20 s after Link appears so the world has finished loading. */
            if (++s_player_frames < 600)
                return;

            const uintptr_t creator = At<uintptr_t>(ActorCreatorInstance);
            if (creator == 0) {
                s_spawn_state = static_cast<int>(SpawnState::NoCreator);
                return;
            }
            if (*reinterpret_cast<const u8*>(creator + ActorCreatorBlockSpawns) != 0) {
                s_spawn_state = static_cast<int>(SpawnState::Blocked);
                return;
            }

            /* 3 units in front of Link, 1 up: forward is (sin yaw, 0, cos yaw). */
            s_spawn_pos[0] = me.pos[0] + 3.0f * std::sin(me.yaw);
            s_spawn_pos[1] = me.pos[1] + 1.0f;
            s_spawn_pos[2] = me.pos[2] + 3.0f * std::cos(me.yaw);

            /* InstParamPack, laid out as the game's own Epona spawn (main+0xA8C10). */
            alignas(16) u8 pack[0xE0] = {};
            const uintptr_t pack_vt = At<uintptr_t>(InstParamPackVtableGot) + 0x10;
            __builtin_memcpy(pack, &pack_vt, sizeof(pack_vt));
            u8* buffer = pack + 0x10;
            reinterpret_cast<void (*)(void*)>(exl::util::modules::GetTargetOffset(InstParamPackBufferClear))(buffer);

            struct SafeString { uintptr_t vtable; const char* str; };
            SafeString key{At<uintptr_t>(SafeStringVtableGot) + 0x10, "@P"};
            reinterpret_cast<void (*)(void*, const void*, const SafeString&, s32, s32)>(
                exl::util::modules::GetTargetOffset(InstParamPackBufferAdd))(buffer, s_spawn_pos, key, 12, 4);

            /* heap: *(*[GOT] + 0x28), as the Epona spawn does */
            const uintptr_t heap_owner = *reinterpret_cast<uintptr_t*>(At<uintptr_t>(SpawnHeapOwnerGot));
            void* heap = *reinterpret_cast<void**>(heap_owner + 0x28);

            using RequestFn = bool (*)(uintptr_t, const char*, void*, void*, void*, void*, s32);
            const bool ok = reinterpret_cast<RequestFn>(exl::util::modules::GetTargetOffset(ActorCreatorRequestCreateActor))(
                creator, config::SpawnTestActor, heap, s_handle, pack, nullptr, 2);
            s_spawn_state = static_cast<int>(ok ? SpawnState::Requested : SpawnState::Refused);
        }
    }

    HOOK_DEFINE_INLINE(FrameHook) {
        static void Callback(exl::hook::InlineCtx*) {
            s_calls.fetch_add(1, std::memory_order_relaxed);
            if (s_get_thread && s_get_name && s_thread.load(std::memory_order_relaxed) == nullptr)
                s_thread = s_get_name(s_get_thread());
            if constexpr (config::TrySpawnTest) {
                const int st = s_spawn_state.load(std::memory_order_relaxed);
                if (st == static_cast<int>(SpawnState::Waiting))
                    TrySpawn();
                else if (st == static_cast<int>(SpawnState::Requested))
                    FinishSpawn();
            }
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

        if constexpr (config::TrySpawnTest) {
            static const char* const names[] = {"waiting for Link", "requested", "refused by the game",
                                                "blocked (spawns disabled)", "no ActorCreator",
                                                "woken", "failed"};
            const int st = s_spawn_state.load();
            uintptr_t unit;
            __builtin_memcpy(&unit, s_handle, sizeof(unit));
            Logging.Log("[albw] spawn test '%s': %s at (%.1f, %.1f, %.1f), handle unit 0x%lx failed %u, "
                        "actor 0x%lx, waited %u frames",
                        config::SpawnTestActor, names[st], s_spawn_pos[0], s_spawn_pos[1], s_spawn_pos[2],
                        unit, static_cast<unsigned>(s_handle[8]), s_proc, s_wait_frames);
        }
    }
}
