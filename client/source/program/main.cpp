/*
 * A Link Between Wilds - Switch module entry point.
 *
 * Loaded into Breath of the Wild by exlaunch (as subsdk9). Current milestone:
 *   1. Start the network thread and join the server.            <- works without offsets
 *   2. Hook the player's per-frame update and send real position. <- needs game_offsets.hpp
 *   3. Draw the other players.                                  <- next milestone
 */
#include "lib.hpp"
#include "program/loggers.hpp"
#include "program/albw_config.hpp"
#include "program/game/game_offsets.hpp"
#include "program/game/game_version.hpp"
#include "program/net/client.hpp"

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

/* The game's entry point, exported by the main executable and resolved at load. */
extern "C" void nnMain();

/*
 * exl_main runs while rtld is still loading modules, before the SDK's own
 * startup has run. nn::os is not initialised yet at that point, so
 * nn::os::CreateThread can't place the thread stack (in Ryujinx: 64 failed
 * MapMemory calls, then an assertion abort). By the time nnMain is called the
 * SDK is fully up, so the network thread is started from here instead.
 */
HOOK_DEFINE_TRAMPOLINE(MainHook) {
    static void Callback() {
        Logging.Log("[albw] game starting, starting network thread");
        albw::net::GetClient().Start();
        Orig();
    }
};

extern "C" void exl_main(void* x0, void* x1) {
    (void)x0; (void)x1;
    exl::hook::Initialize();
    Logging.Log("[albw] A Link Between Wilds loaded");

    auto& client = albw::net::GetClient();

    /* Offsets are for 1.0.0 only. On any other build, hook and read nothing and
       fall back to the test pattern, so the network path can still be tested. */
    albw::game::DetectGameVersion();
    const bool supported = albw::game::IsSupportedGame();

    if (supported && albw::game::offsets::HavePlayerHook()) {
        PlayerUpdateHook::InstallAtOffset(albw::game::offsets::PlayerUpdate);
        Logging.Log("[albw] player hook installed at main+0x%lx", albw::game::offsets::PlayerUpdate);
    } else if constexpr (albw::config::SendTestPatternWithoutOffsets) {
        Logging.Log(supported ? "[albw] no player offsets yet, sending test pattern"
                              : "[albw] unsupported game version, sending test pattern");
        client.EnableTestPattern();
    }

    /* Too early to create threads here; see MainHook. */
    MainHook::InstallAtFuncPtr(nnMain);
}

extern "C" NORETURN void exl_exception_entry() {
    /* Only used for applets/sysmodules, not games. */
    EXL_ABORT("Default exception handler called!");
}
