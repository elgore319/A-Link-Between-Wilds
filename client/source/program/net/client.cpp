#include "client.hpp"

#include "lib.hpp"
#include <nn/os.hpp>
#include "nn_socket.hpp"
#include "socket_api.hpp"
#include "elf_symbols.hpp"
#include "program/albw_config.hpp"
#include "program/config/config_file.hpp"
#include "program/game/player_reader.hpp"
#include "program/game/frame_probe.hpp"
#include "program/game/game_version.hpp"
#include "program/loggers.hpp"
#include "program/game/symbols.hpp"

namespace albw::net {

    namespace {
        /* nn::socket needs a page-aligned memory pool. These are the sizes commonly
           used by other Switch online mods; shrink if the game runs short on memory. */
        constexpr size_t SocketPoolSize      = 0x600000;
        constexpr size_t SocketAllocPoolSize = 0x20000;
        constexpr s32    SocketConcurrency   = 14;
        alignas(0x1000) u8 s_socket_pool_fallback[SocketPoolSize];

        constexpr size_t ThreadStackSize = 0x8000;
        nn::os::ThreadType s_thread;

        /* Thread stacks and the socket pool must be game-heap memory; see game::AllocGameHeap. */
        void* AllocGameHeap(size_t size) {
            void* p = game::AllocGameHeap(size);
            if (p == nullptr)
                Logging.Log("[albw] game heap allocation of 0x%lx bytes failed", size);
            return p;
        }

        Client s_client;
        SocketApi s_api;

        void Sleep(s64 ms) { nn::os::SleepThread(nn::TimeSpan::FromMilliSeconds(ms)); }

        /* The system tick runs at 19.2 MHz on every Switch. */
        s64 NowUs() { return nn::os::GetSystemTick().GetInt64Value() * 10 / 192; }

        void CopyName(char* dst, const char* src, size_t max) {
            size_t i = 0;
            for (; i < max && src[i] != '\0'; i++) dst[i] = src[i];
            for (; i < max; i++) dst[i] = '\0';
        }
    }

    Client& GetClient() { return s_client; }

    void Client::Lock() { while (m_lock.test_and_set(std::memory_order_acquire)) { /* spin */ } }
    void Client::Unlock() { m_lock.clear(std::memory_order_release); }

    void Client::Start() {
        if (m_status.load() != Status::Off)
            return;
        m_status = Status::Connecting;

        void* stack = AllocGameHeap(ThreadStackSize);
        if (stack == nullptr) {
            Logging.Log("[albw] could not allocate the network thread stack from the game heap");
            m_status = Status::Error;
            return;
        }
        Logging.Log("[albw] network thread stack @ 0x%lx", reinterpret_cast<uintptr_t>(stack));

        /* Priority 16 is roughly "normal"; core 2 keeps us off the game's busiest core. */
        Result rc = nn::os::CreateThread(&s_thread, ThreadEntry, this, stack, ThreadStackSize, 16, 2);
        if (rc != 0) {
            Logging.Log("[albw] CreateThread failed: 0x%x", rc);
            m_status = Status::Error;
            return;
        }
        nn::os::StartThread(&s_thread);
    }

    void Client::ThreadEntry(void* arg) {
        static_cast<Client*>(arg)->Run();
    }

    void Client::SetLocalState(const float pos[3], float rot_y, u32 game_tick) {
        Lock();
        m_pos[0] = pos[0]; m_pos[1] = pos[1]; m_pos[2] = pos[2];
        m_rot_y = rot_y;
        m_game_tick = game_tick;
        m_have_local = true;
        Unlock();
    }

    void Client::ClearLocalState() {
        Lock();
        m_have_local = false;
        Unlock();
    }

    bool Client::GetRemote(int id, RemotePlayer& out) {
        if (id < 0 || id >= ALBW_MAX_PLAYERS)
            return false;
        Lock();
        out = m_remote[id];
        Unlock();
        return out.active;
    }

    bool Client::OpenSocket() {
        /* Step 1: find the socket functions in the game (decision 0011). If any is
           missing we stop here, and the game carries on without networking. */
        if (const char* missing = ResolveSocketApi(s_api)) {
            Logging.Log("[albw] networking off: the game doesn't provide %s. The game keeps running; "
                        "send the test report so the socket names can be fixed.", missing);
            LogSocketExports();
            return false;
        }

        /* Step 2: start the socket library. */
        if (s_api.Initialize) {
            Logging.Log("[albw] net step: initializing sockets");
            /* Prefer game-heap memory (the pool becomes transfer memory, which may have
               the same heap-only rule as thread stacks); fall back to .bss. */
            void* pool = AllocGameHeap(SocketPoolSize);
            Logging.Log("[albw] socket pool from %s", pool ? "game heap" : "module .bss");
            if (pool == nullptr)
                pool = s_socket_pool_fallback;
            Result rc = s_api.Initialize(pool, SocketPoolSize, SocketAllocPoolSize, SocketConcurrency);
            /* A non-zero result can mean the game already initialized sockets; carry on and
               let Socket() tell us whether networking actually works. */
            Logging.Log("[albw] nn::socket::Initialize -> 0x%x", rc);
        } else {
            Logging.Log("[albw] no nn::socket::Initialize(pool, ...) in this game; trying without it");
        }

        /* Step 3: open a UDP socket. */
        Logging.Log("[albw] net step: opening UDP socket");
        m_fd = s_api.Socket(AfInet, SockDgram, IpProtoUdp);
        if (m_fd < 0) {
            Logging.Log("[albw] Socket() failed, errno %d", s_api.LastErrno());
            LogSocketExports();
            return false;
        }

        const config::Settings& cfg = config::Get();
        sockaddr_in addr = {};
        addr.sin_len = sizeof(addr);
        addr.sin_family = AfInet;
        addr.sin_port = Htons(cfg.server_port);
        if (!ParseIpv4(cfg.server_ip, &addr.sin_addr.s_addr)) {
            Logging.Log("[albw] bad server IP '%s': use four numbers like 192.168.1.20 in config.ini", cfg.server_ip);
            return false;
        }

        /* Step 4: "connecting" a UDP socket just fixes the destination, so Send/Recv
           only talk to the server and packets from anyone else are dropped by the OS. */
        Logging.Log("[albw] net step: connecting to %s:%d", cfg.server_ip, cfg.server_port);
        if (s_api.Connect(m_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
            Logging.Log("[albw] Connect() failed, errno %d", s_api.LastErrno());
            return false;
        }
        Logging.Log("[albw] socket ready, server %s:%d", cfg.server_ip, cfg.server_port);
        return true;
    }

    void Client::SendPacket(const void* data, size_t size) {
        s64 n = s_api.Send(m_fd, data, size, 0);
        if (n < 0) {
            /* Log the first failure and then only every 200th, so a dead link
               doesn't flood the log at 20 packets a second. */
            if (m_send_errors++ % 200 == 0)
                Logging.Log("[albw] Send() failed, errno %d (%u failure(s) so far)", s_api.LastErrno(), m_send_errors);
        } else {
            m_sent++;
        }
    }

    void Client::Join() {
        albw_hello hello = {};
        CopyName(hello.name, config::Get().player_name, ALBW_NAME_LEN);

        int attempts = 0;
        while (m_status.load() == Status::Connecting) {
            albw_init_header(&hello.hdr, ALBW_PKT_HELLO, ALBW_INVALID_PLAYER, ++m_seq);
            SendPacket(&hello, sizeof(hello));
            if (attempts++ % 10 == 0)
                Logging.Log("[albw] sent HELLO (attempt %d)", attempts);
            if (attempts == 10) {
                const config::Settings& cfg = config::Get();
                Logging.Log("[albw] no answer from the server at %s:%d after 10 tries. Is albw_server.py running, "
                            "with the same port? If it's on another PC, check server_ip in config.ini and that "
                            "PC's firewall. Still trying.", cfg.server_ip, cfg.server_port);
            }

            /* Wait up to ~1s for WELCOME/REJECT, then resend. */
            for (int i = 0; i < 20 && m_status.load() == Status::Connecting; i++) {
                Pump();
                Sleep(50);
            }
        }
    }

    void Client::Pump() {
        alignas(8) u8 buf[512];
        while (true) {
            s64 n = s_api.Recv(m_fd, buf, sizeof(buf), MsgDontWait);
            if (n <= 0)
                return;
            m_received++;
            HandlePacket(buf, static_cast<size_t>(n));
        }
    }

    void Client::HandlePacket(const u8* data, size_t size) {
        if (size < sizeof(albw_header))
            return;
        albw_header hdr;
        __builtin_memcpy(&hdr, data, sizeof(hdr));
        if (hdr.magic != ALBW_MAGIC || hdr.version != ALBW_PROTOCOL_VERSION)
            return;

        switch (hdr.type) {
            case ALBW_PKT_WELCOME: {
                if (size != sizeof(albw_welcome)) return;
                m_my_id = hdr.player_id;
                m_status = Status::Connected;
                Logging.Log("[albw] joined as player %d", hdr.player_id);
                break;
            }
            case ALBW_PKT_REJECT: {
                if (size != sizeof(albw_reject)) return;
                albw_reject rej;
                __builtin_memcpy(&rej, data, sizeof(rej));
                Logging.Log("[albw] server rejected us (reason %d): %s", rej.reason,
                            rej.reason == ALBW_REJECT_FULL ? "the server is full" :
                            rej.reason == ALBW_REJECT_BAD_VERSION ? "the server is a different version; update the mod and the server together" :
                            "unknown reason");
                m_status = Status::Rejected;
                break;
            }
            case ALBW_PKT_PLAYER_JOIN: {
                if (size != sizeof(albw_player_join) || hdr.player_id >= ALBW_MAX_PLAYERS) return;
                albw_player_join join;
                __builtin_memcpy(&join, data, sizeof(join));
                Lock();
                RemotePlayer& rp = m_remote[hdr.player_id];
                rp = RemotePlayer {};
                rp.active = true;
                CopyName(rp.name, join.name, ALBW_NAME_LEN);
                rp.name[ALBW_NAME_LEN] = '\0';
                Unlock();
                Logging.Log("[albw] player %d joined", hdr.player_id);
                break;
            }
            case ALBW_PKT_PLAYER_LEAVE: {
                if (hdr.player_id >= ALBW_MAX_PLAYERS) return;
                Lock();
                m_remote[hdr.player_id].active = false;
                Unlock();
                Logging.Log("[albw] player %d left", hdr.player_id);
                break;
            }
            case ALBW_PKT_PLAYER_STATE: {
                if (size != sizeof(albw_player_state) || hdr.player_id >= ALBW_MAX_PLAYERS) return;
                Lock();
                RemotePlayer& rp = m_remote[hdr.player_id];
                /* Drop out-of-order packets (signed compare handles wraparound). */
                if (!rp.active || rp.packets == 0 || static_cast<s32>(hdr.seq - rp.last_seq) > 0) {
                    __builtin_memcpy(&rp.last, data, sizeof(rp.last));
                    rp.last_seq = hdr.seq;
                    rp.packets++;
                    rp.active = true;
                    rp.motion.Push(rp.last.pos, rp.last.rot_y, rp.last.vel, rp.last.game_tick,
                                   1000000 / config::SendRateHz, NowUs());
                }
                Unlock();
                break;
            }
            default:
                break;
        }
    }

    void Client::SendState() {
        albw_player_state st = {};
        float dt = 1.0f / config::SendRateHz;

        Lock();
        bool have = m_have_local;
        for (int i = 0; i < 3; i++) {
            st.pos[i] = m_pos[i];
            st.vel[i] = (m_pos[i] - m_prev_pos[i]) / dt;
            m_prev_pos[i] = m_pos[i];
        }
        st.rot_y = m_rot_y;
        st.game_tick = m_game_tick;
        Unlock();

        if (!have)
            return;
        st.flags = ALBW_STATE_GROUNDED;
        albw_init_header(&st.hdr, ALBW_PKT_PLAYER_STATE, static_cast<u16>(m_my_id.load()), ++m_seq);
        SendPacket(&st, sizeof(st));
    }

    void Client::StepTestPattern() {
        /* Rotate a 5-unit radius vector a little each send (no libm needed). At 20 Hz this
           is one lap every ~8 seconds. cos/sin of 0.04 rad: */
        constexpr float c = 0.99920011f, s = 0.03998933f;
        float x = m_test_dir[0], z = m_test_dir[1];
        m_test_dir[0] = x * c - z * s;
        m_test_dir[1] = x * s + z * c;
        float pos[3] = { m_test_dir[0], 0.0f, m_test_dir[1] };
        SetLocalState(pos, 0.0f, ++m_test_tick);
    }

    bool Client::GetRemotePose(int id, RemotePose& out) {
        if (id < 0 || id >= ALBW_MAX_PLAYERS)
            return false;
        const s64 now = NowUs();
        Lock();
        bool ok = m_remote[id].active && m_remote[id].motion.Sample(now, out);
        Unlock();
        return ok;
    }

    void Client::LogStatus() {
        int others = 0;
        Lock();
        for (int i = 0; i < ALBW_MAX_PLAYERS; i++)
            if (m_remote[i].active && i != m_my_id.load()) others++;
        Unlock();
        Logging.Log("[albw] status: player %d, %u packets sent, %u received, %d other player(s), %u send error(s)",
                    m_my_id.load(), m_sent, m_received, others, m_send_errors);
        for (int i = 0; i < ALBW_MAX_PLAYERS; i++) {
            RemotePose pose;
            if (i != m_my_id.load() && GetRemotePose(i, pose))
                Logging.Log("[albw] player %d is at (%.1f, %.1f, %.1f)%s", i, pose.pos[0], pose.pos[1], pose.pos[2],
                            pose.fresh ? "" : " (not heard from lately)");
        }
        if (config::RunFrameProbe && game::IsSupportedGame())
            game::LogFrameProbe();
    }

    void Client::StepPlayerReader() {
        m_reader_tick++;
        game::PlayerSample sample;
        bool present = game::ReadPlayer(sample);

        if (present != m_player_present) {
            m_player_present = present;
            if (present) {
                Logging.Log("[albw] player in world at (%.1f, %.1f, %.1f)", sample.pos[0], sample.pos[1], sample.pos[2]);
            } else {
                Logging.Log("[albw] player not in world, pausing state updates");
            }
        }

        if (!present) {
            /* Stop sending until the player is back (title screen, loading). The ping
               keeps us joined, so other players just see us stand still. */
            ClearLocalState();
            return;
        }

        /* Set the previous position to the current one on the first sample after a
           gap, so the velocity sent with it isn't a huge jump. */
        Lock();
        bool had_local = m_have_local;
        Unlock();
        if (!had_local) {
            Lock();
            for (int i = 0; i < 3; i++) m_prev_pos[i] = sample.pos[i];
            Unlock();
        }
        SetLocalState(sample.pos, sample.yaw, m_reader_tick);

        /* Every 5 s, log what we read, plus PlayerInfo::mPlayerPos for comparison,
           so the offsets can be checked from the Ryujinx log alone. */
        if (m_reader_tick % (config::SendRateHz * 5) == 0) {
            float info_pos[3] = {};
            bool have_info = game::ReadPlayerInfoPos(info_pos);
            Logging.Log("[albw] player pos (%.2f, %.2f, %.2f) yaw %.3f | PlayerInfo pos %s(%.2f, %.2f, %.2f)",
                        sample.pos[0], sample.pos[1], sample.pos[2], sample.yaw,
                        have_info ? "" : "unreadable ", info_pos[0], info_pos[1], info_pos[2]);
        }
    }

    void Client::Run() {
        /* Give the game a few seconds to finish booting before we touch the network. */
        Sleep(5000);

        /* Read config.ini here rather than in exl_main: the filesystem is certainly
           up by now, and a slow SD card can't stall the game's boot. */
        config::Load();

        if (!OpenSocket()) {
            m_status = Status::Error;
            Logging.Log("[albw] networking stopped (see the lines above). The game is unaffected.");
            return;
        }

        Join();
        if (m_status.load() != Status::Connected)
            return;

        Logging.Log("[albw] sending our position %d times a second%s", config::SendRateHz,
                    m_test_pattern ? " (test pattern: a fake player walking in a circle)" : "");

        const s64 period_ms = 1000 / config::SendRateHz;
        int ticks_since_ping = 0;
        int ticks_since_status = 0;
        while (true) {
            Pump();
            if (m_player_reader)
                StepPlayerReader();
            else if (m_test_pattern)
                StepTestPattern();
            SendState();

            if (++ticks_since_ping >= config::SendRateHz) {
                ticks_since_ping = 0;
                albw_ping ping = {};
                albw_init_header(&ping.hdr, ALBW_PKT_PING, static_cast<u16>(m_my_id.load()), ++m_seq);
                ping.client_time = static_cast<u64>(nn::os::GetSystemTick().GetInt64Value());
                SendPacket(&ping, sizeof(ping));
            }

            /* A heartbeat every 30 s: proves the module is still alive, and the test
               script reads it to tell "still running" from "crashed". */
            if (++ticks_since_status >= 30 * config::SendRateHz) {
                ticks_since_status = 0;
                LogStatus();
            }
            Sleep(period_ms);
        }
    }
}
