/*
 * A Link Between Wilds - Switch module entry point.
 *
 * Loaded into Breath of the Wild by exlaunch (as subsdk9). Milestones:
 *   1. Start the network thread and join the server.              <- done
 *   2. Send our real position, read via the PlayerInfo pointer chain. <- awaiting in-game test
 *   3. Draw the other players.                                    <- next
 */
#include "lib.hpp"
#include "program/loggers.hpp"
#include "program/albw_config.hpp"
#include "program/game/game_offsets.hpp"
#include "program/game/game_version.hpp"
#include "program/game/player_scan_runner.hpp"
#include "program/game/frame_probe.hpp"
#include "program/game/symbols.hpp"
#include "program/net/client.hpp"
#include <nn/os.hpp>

namespace {
    u32 s_frame = 0;

    template<typename T>
    T ReadField(uintptr_t base, uintptr_t offset) {
        T value;
        __builtin_memcpy(&value, reinterpret_cast<const void*>(base + offset), sizeof(T));
        return value;
    }
}

/*
 * Inline hook: runs just before the hooked instruction, sees the CPU registers,
 * and returns. The game's own code is untouched, which makes this the safest
 * kind of hook to start with: a wrong offset can't corrupt the call itself.
 */
HOOK_DEFINE_INLINE(PlayerUpdateHook) {
    static void Callback(exl::hook::InlineCtx* ctx) {
        uintptr_t player = ctx->X[0];
        s_frame++;
        if (player == 0)
            return;

        if constexpr (albw::game::offsets::HavePlayerFields()) {
            using namespace albw::game::offsets;
            float pos[3] = {
                ReadField<float>(player, PlayerPosX),
                ReadField<float>(player, PlayerPosY),
                ReadField<float>(player, PlayerPosZ),
            };
            float rot = PlayerRotY != 0 ? ReadField<float>(player, PlayerRotY) : 0.0f;
            albw::net::GetClient().SetLocalState(pos, rot, s_frame);
        } else if (s_frame % 60 == 0) {
            /* Hook found but fields not yet: log the object pointer so you can
               inspect it in a memory viewer and find the position floats. */
            Logging.Log("[albw] player object @ 0x%lx (frame %u)", player, s_frame);
        }
    }
};

/*
 * When to start the network thread.
 *
 * Its stack must come from the game's heap (see AllocGameHeap in client.cpp),
 * and that heap isn't ready in exl_main or even at the start of nnMain (run 4:
 * no allocator yet). The game's own heap is certainly up by the time the game
 * creates its first thread, since that thread's stack comes from it. So hook
 * nn::os::CreateThread and start ours just before the game's first one.
 * Both overloads are hooked; our own CreateThread call passes straight through
 * because s_net_started is already set.
 */
namespace {
    bool s_net_started = false;

    void StartNetworkOnce() {
        if (s_net_started)
            return;
        s_net_started = true;
        Logging.Log("[albw] game is creating its first thread; starting network thread");
        albw::net::GetClient().Start();

        /* The scan only reads, through checked reads, so it also runs on 1.6.0,
           where the answer is already known and can check the scanner itself.
           Its thread needs a game-heap stack too, so it starts here as well. */
        if constexpr (albw::config::RunPlayerScan) {
            if (albw::game::GetGameVersion() != albw::game::GameVersion::Unknown)
                albw::game::StartPlayerScan();
            else
                Logging.Log("[albw] scan: skipped, unrecognised game build");
        }
    }
}

HOOK_DEFINE_TRAMPOLINE(CreateThreadHook) {
    static Result Callback(nn::os::ThreadType* t, nn::os::ThreadFunction f, void* arg, void* stack, size_t size, s32 prio, s32 core) {
        StartNetworkOnce();
        return Orig(t, f, arg, stack, size, prio, core);
    }
};

HOOK_DEFINE_TRAMPOLINE(CreateThreadNoCoreHook) {
    static Result Callback(nn::os::ThreadType* t, nn::os::ThreadFunction f, void* arg, void* stack, size_t size, s32 prio) {
        StartNetworkOnce();
        return Orig(t, f, arg, stack, size, prio);
    }
};

namespace {
    void InstallThreadHooks() {
        using exl::util::ModuleIndex;
        int installed = 0;
        if (uintptr_t a = albw::game::FindExport(ModuleIndex::Sdk, "_ZN2nn2os12CreateThreadEPNS0_10ThreadTypeEPFvPvES3_S3_mii")) {
            CreateThreadHook::InstallAtPtr(a);
            installed++;
        }
        if (uintptr_t a = albw::game::FindExport(ModuleIndex::Sdk, "_ZN2nn2os12CreateThreadEPNS0_10ThreadTypeEPFvPvES3_S3_mi")) {
            CreateThreadNoCoreHook::InstallAtPtr(a);
            installed++;
        }
        Logging.Log("[albw] %d CreateThread hook(s) installed", installed);
    }
}

extern "C" void exl_main(void* x0, void* x1) {
    (void)x0; (void)x1;
    exl::hook::Initialize();
    Logging.Log("[albw] A Link Between Wilds loaded");

    auto& client = albw::net::GetClient();

    /* Offsets are for 1.0.0 only. On any other build, read nothing and fall back
       to the test pattern, so the network path can still be tested.
       Where our player's state comes from, in order of preference (decision 0007):
       1. reading the PlayerInfo pointer chain from the network thread,
       2. an inline hook on a per-frame player function (kept for later, e.g. if
          reads need to be synchronized with the game thread),
       3. a generated test pattern. */
    albw::game::DetectGameVersion();
    const bool supported = albw::game::IsSupportedGame();

    if (supported && albw::config::ReadPlayerFromMemory && albw::game::offsets::HavePlayerPointerChain()) {
        Logging.Log("[albw] reading player from PlayerInfo (main+0x%lx)", albw::game::offsets::PlayerInfoInstance);
        client.EnablePlayerReader();
    } else if (supported && albw::game::offsets::HavePlayerHook()) {
        PlayerUpdateHook::InstallAtOffset(albw::game::offsets::PlayerUpdate);
        Logging.Log("[albw] player hook installed at main+0x%lx", albw::game::offsets::PlayerUpdate);
    } else if constexpr (albw::config::SendTestPatternWithoutOffsets) {
        Logging.Log(supported ? "[albw] no player offsets yet, sending test pattern"
                              : "[albw] unsupported game version, sending test pattern");
        client.EnableTestPattern();
    }

    if (supported && albw::config::RunFrameProbe)
        albw::game::InstallFrameHook();

    /* Too early to create threads here; see CreateThreadHook. */
    InstallThreadHooks();
}

extern "C" NORETURN void exl_exception_entry() {
    /* Only used for applets/sysmodules, not games. */
    EXL_ABORT("Default exception handler called!");
}
