#include "actor_spawn.hpp"

#include "lib.hpp"
#include "lib/util/modules.hpp"
#include "program/game/game_offsets.hpp"
#include "program/game/player_math.hpp"
#include "program/game/player_reader.hpp"
#include <cmath>

namespace albw::game {

    namespace {
        uintptr_t Main(uintptr_t offset) { return exl::util::modules::GetTargetOffset(offset); }
        template<typename T> T Global(uintptr_t offset) { return *reinterpret_cast<T*>(Main(offset)); }

        struct SafeString { uintptr_t vtable; const char* str; };
    }

    const char* ActorSpawn::StateName() const {
        switch (m_state) {
            case State::Idle: return "idle";
            case State::Requested: return "requested";
            case State::Ready: return "ready";
            case State::Refused: return "refused by the game";
            case State::Blocked: return "blocked (spawns disabled)";
            case State::NoCreator: return "no ActorCreator";
            case State::Failed: return "failed";
        }
        return "?";
    }

    void ActorSpawn::Reset() {
        __builtin_memset(m_handle, 0, sizeof(m_handle));
        m_actor = 0;
        m_state = State::Idle;
    }

    bool ActorSpawn::Request(const char* name, const float pos[3]) {
        using namespace offsets;
        Reset();
        const uintptr_t creator = Global<uintptr_t>(ActorCreatorInstance);
        if (creator == 0) {
            m_state = State::NoCreator;
            return false;
        }
        if (*reinterpret_cast<const uint8_t*>(creator + ActorCreatorBlockSpawns) != 0) {
            m_state = State::Blocked;
            return false;
        }

        /* InstParamPack, laid out as the game's own Epona spawn (main+0xA8C10). */
        alignas(16) uint8_t pack[0xE0] = {};
        const uintptr_t pack_vt = Global<uintptr_t>(InstParamPackVtableGot) + 0x10;
        __builtin_memcpy(pack, &pack_vt, sizeof(pack_vt));
        uint8_t* buffer = pack + 0x10;
        reinterpret_cast<void (*)(void*)>(Main(InstParamPackBufferClear))(buffer);

        float p[3] = {pos[0], pos[1], pos[2]};
        SafeString key{Global<uintptr_t>(SafeStringVtableGot) + 0x10, "@P"};
        reinterpret_cast<void (*)(void*, const void*, const SafeString&, int32_t, int32_t)>(
            Main(InstParamPackBufferAdd))(buffer, p, key, 12, 4);

        /* heap: *(*[GOT] + 0x28), as the Epona spawn does */
        const uintptr_t heap_owner = *reinterpret_cast<uintptr_t*>(Global<uintptr_t>(SpawnHeapOwnerGot));
        void* heap = *reinterpret_cast<void**>(heap_owner + 0x28);

        using RequestFn = bool (*)(uintptr_t, const char*, void*, void*, void*, void*, int32_t);
        const bool ok = reinterpret_cast<RequestFn>(Main(ActorCreatorRequestCreateActor))(
            creator, name, heap, m_handle, pack, nullptr, 2);
        m_state = ok ? State::Requested : State::Refused;
        return ok;
    }

    bool ActorSpawn::Poll() {
        using namespace offsets;
        if (m_state == State::Ready)
            return true;
        if (m_state != State::Requested)
            return false;
        if (m_handle[8] != 0) {
            m_state = State::Failed;
            return false;
        }
        if (!reinterpret_cast<bool (*)(void*)>(Main(BaseProcHandleIsProcReady))(m_handle))
            return false;
        m_actor = reinterpret_cast<uintptr_t (*)(void*)>(Main(BaseProcHandleGetProc))(m_handle);
        reinterpret_cast<void (*)(void*)>(Main(BaseProcHandleReleaseAndWakeProc))(m_handle);
        m_state = m_actor ? State::Ready : State::Failed;
        return m_actor != 0;
    }

    bool ReadActorTransform(uintptr_t actor, float pos[3], float* yaw) {
        const uintptr_t m = actor + offsets::ActorMtx;
        if (actor == 0 || (m & 3) != 0 || !IsReadable(m, sizeof(float) * 12))
            return false;
        float mtx[12];
        __builtin_memcpy(mtx, reinterpret_cast<const void*>(m), sizeof(mtx));
        pos[0] = mtx[3]; pos[1] = mtx[7]; pos[2] = mtx[11];
        if (yaw)
            *yaw = math::Atan2(mtx[2], mtx[10]);
        return math::IsFinite(pos[0]) && math::IsFinite(pos[1]) && math::IsFinite(pos[2]);
    }

    bool DeleteActor(uintptr_t actor) {
        if (actor == 0 || !IsReadable(actor, 0x80))
            return false;
        return reinterpret_cast<bool (*)(uintptr_t, int)>(
            exl::util::modules::GetTargetOffset(offsets::BaseProcDeleteLater))(actor, 0);
    }

    namespace {
        uintptr_t ASListOf(uintptr_t actor) {
            uintptr_t list = 0;
            if (actor == 0 || !IsReadable(actor + offsets::ActorASList, 8))
                return 0;
            __builtin_memcpy(&list, reinterpret_cast<const void*>(actor + offsets::ActorASList), 8);
            return list != 0 && IsReadable(list, 0xC8) ? list : 0;
        }
    }

    const char* GetActorAS(uintptr_t actor, int slot) {
        const uintptr_t list = ASListOf(actor);
        if (list == 0 || slot < 0 || slot >= *reinterpret_cast<const int32_t*>(list + 0xB8))
            return nullptr;
        const auto* name = reinterpret_cast<const SafeString*>(
            reinterpret_cast<uintptr_t (*)(uintptr_t, int, int)>(Main(offsets::ASListGetASName))(list, slot, 0));
        if (name == nullptr || !IsReadable(reinterpret_cast<uintptr_t>(name), sizeof(SafeString)) ||
            name->str == nullptr || !IsReadable(reinterpret_cast<uintptr_t>(name->str), 1))
            return nullptr;
        return name->str;
    }

    bool SetActorAS(uintptr_t actor, const char* name, int slot) {
        const uintptr_t list = ASListOf(actor);
        /* (+0xB8: the slot count, which setASByName checks too) */
        if (list == 0 || slot < 0 || slot >= *reinterpret_cast<const int32_t*>(list + 0xB8))
            return false;
        SafeString s{Global<uintptr_t>(offsets::SafeStringVtableGot) + 0x10, name};
        reinterpret_cast<void (*)(uintptr_t, const SafeString&, int, int, bool, float, float)>(
            Main(offsets::ASListSetASByName))(list, s, slot, 0, true, -1.0f, -1.0f);
        return true;
    }

    bool WriteActorTransform(uintptr_t actor, const float pos[3], float yaw) {
        const uintptr_t m = actor + offsets::ActorMtx;
        if (actor == 0 || (m & 3) != 0 || !IsReadable(m, sizeof(float) * 12))
            return false;
        const float s = std::sin(yaw), c = std::cos(yaw);
        const float mtx[12] = {
             c, 0, s, pos[0],
             0, 1, 0, pos[1],
            -s, 0, c, pos[2],
        };
        __builtin_memcpy(reinterpret_cast<void*>(m), mtx, sizeof(mtx));

        /* The game rewrites mMtx from physics each frame, so move that too:
           the character controller if there is one (NPCs, animals)... */
        const uintptr_t cc = reinterpret_cast<uintptr_t (*)(uintptr_t)>(
            exl::util::modules::GetTargetOffset(offsets::ActorGetCharacterController))(actor);
        if (cc != 0) {
            reinterpret_cast<void (*)(uintptr_t, const float*)>(
                exl::util::modules::GetTargetOffset(offsets::CharacterControllerSetTransform))(cc, mtx);
            return true;
        }
        /* ...otherwise the main rigid body (items, objects). */
        const uintptr_t body_slot = actor + offsets::ActorMainBody;
        if (!IsReadable(body_slot, sizeof(uintptr_t)))
            return false;
        uintptr_t body;
        __builtin_memcpy(&body, reinterpret_cast<const void*>(body_slot), sizeof(body));
        if (body == 0 || (body & 7) != 0 || !IsReadable(body, 0xC0))
            return true;   /* no physics body: mMtx is all there is */
        reinterpret_cast<void (*)(uintptr_t, const float*, bool)>(
            exl::util::modules::GetTargetOffset(offsets::RigidBodySetTransform))(body, mtx, true);
        return true;
    }
}
