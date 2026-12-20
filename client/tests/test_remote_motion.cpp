/*
 * Host-side tests for client/source/program/net/remote_motion.hpp.
 *
 *     g++ -std=c++20 -Wall -Wextra -Werror -I../source -I../../protocol test_remote_motion.cpp -o test_remote_motion && ./test_remote_motion
 */
#include "program/net/remote_motion.hpp"

#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>

using albw::net::RemoteMotion;
using albw::net::RemotePose;

namespace {
    int g_failed = 0;
    int g_checks = 0;

    #define CHECK(cond) do { \
        g_checks++; \
        if (!(cond)) { g_failed++; std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

    constexpr int64_t Tick = 50000;      /* 20 Hz */
    constexpr int64_t T0   = 1000000000;

    bool Near(double a, double b, double eps = 1e-2) { return std::fabs(a - b) <= eps; }

    bool Push(RemoteMotion& m, float x, uint32_t tick, int64_t now, float vx = 0, float yaw = 0) {
        const float pos[3] = { x, 10.0f, -5.0f };
        const float vel[3] = { vx, 0, 0 };
        return m.Push(pos, yaw, vel, tick, Tick, now);
    }

    void TestEmptyAndSingle() {
        RemoteMotion m;
        RemotePose p;
        CHECK(!m.Sample(T0, p));
        CHECK(Push(m, 3, 1, T0));
        CHECK(m.Sample(T0, p));
        CHECK(p.fresh && Near(p.pos[0], 3) && Near(p.pos[1], 10) && Near(p.pos[2], -5));
        m.Reset();
        CHECK(!m.Sample(T0, p));
    }

    void TestSteadyRun() {
        /* 5 units/s, packets exactly on time: the pose is where they were 100 ms ago. */
        RemoteMotion m;
        RemotePose p;
        for (int i = 0; i < 100; i++) {
            Push(m, 0.25f * i, 1 + i, T0 + i * Tick, 5);
            if (i < 3) continue;
            for (int64_t sub = 0; sub < Tick; sub += 16667) {
                CHECK(m.Sample(T0 + i * Tick + sub, p));
                CHECK(Near(p.pos[0], 5.0 * (i * Tick + sub - RemoteMotion::DelayUs) / 1e6));
            }
        }
    }

    void TestJitterAndLoss() {
        /* Up to 40 ms late and every 7th packet lost: no frame may jump or go backwards. */
        RemoteMotion m;
        RemotePose p;
        const int64_t late[5] = { 0, 40000, 10000, 30000, 5000 };
        int next = 0;
        bool have = false;
        float prev = 0;
        for (int64_t t = 0; t < 200 * Tick; t += 16667) {
            while (next < 200 && next * Tick + late[next % 5] <= t) {
                if (next % 7 != 3)
                    Push(m, 0.25f * next, 1 + next, T0 + next * Tick + late[next % 5], 5);
                next++;
            }
            if (!m.Sample(T0 + t, p)) continue;
            if (have && t > 20 * Tick) {
                const float step = p.pos[0] - prev;   /* ideal: 0.083 */
                CHECK(step > 0.0f && step < 0.2f);
            }
            prev = p.pos[0];
            have = true;
        }
    }

    void TestCoastThenStop() {
        RemoteMotion m;
        RemotePose p;
        Push(m, 0, 1, T0, 5);
        Push(m, 0.25f, 2, T0 + Tick, 5);
        const int64_t last = T0 + Tick + RemoteMotion::DelayUs;
        m.Sample(last + 100000, p);
        CHECK(Near(p.pos[0], 0.75));
        m.Sample(last + 1000000, p);
        CHECK(p.fresh && Near(p.pos[0], 1.25));   /* stopped after 200 ms */
        m.Sample(last + 5000000, p);
        CHECK(!p.fresh && Near(p.pos[0], 1.25));
        /* Back after the gap. */
        Push(m, 2, 200, last + 5000000, 0);
        m.Sample(last + 5000000 + RemoteMotion::DelayUs, p);
        CHECK(p.fresh && Near(p.pos[0], 2));
    }

    void TestWarp() {
        /* Sent velocity is huge on the warp packet; neither sliding nor coasting may use it. */
        RemoteMotion m;
        RemotePose p;
        Push(m, 0, 1, T0);
        Push(m, 0, 2, T0 + Tick);
        Push(m, 3000, 3, T0 + 2 * Tick, 60000);
        for (int64_t t = 0; t < 10 * Tick; t += 5000) {
            m.Sample(T0 + t, p);
            CHECK(Near(p.pos[0], 0) || Near(p.pos[0], 3000));
        }
        CHECK(Near(p.pos[0], 3000));
    }

    void TestYawShortWay() {
        RemoteMotion m;
        RemotePose p;
        Push(m, 0, 1, T0, 0, 3.1f);
        Push(m, 0, 2, T0 + Tick, 0, -3.1f);
        m.Sample(T0 + Tick / 2 + RemoteMotion::DelayUs, p);
        CHECK(std::fabs(p.yaw) > 3.1f);
    }

    void TestUnwrappedYaw() {
        /* Found in-game: a sender that counts turns froze once its yaw passed 100. */
        for (float turns : { 1.0f, 20.0f, 5000.0f, -5000.0f }) {
            RemoteMotion m;
            RemotePose p;
            CHECK(Push(m, 7, 1, T0, 0, 1.0f + turns * 6.2831853f));
            CHECK(m.Sample(T0, p));
            CHECK(Near(p.pos[0], 7) && Near(p.yaw, 1.0, 0.01));
        }
    }

    void TestBadInputAndRestart() {
        RemoteMotion m;
        RemotePose p;
        const float inf = std::numeric_limits<float>::infinity();
        const float nan = std::numeric_limits<float>::quiet_NaN();
        CHECK(!Push(m, nan, 1, T0));
        CHECK(!Push(m, inf, 1, T0));
        CHECK(!Push(m, 1e9f, 1, T0));
        CHECK(!Push(m, 0, 1, T0, nan));
        CHECK(!Push(m, 0, 1, T0, 0, 1e30f));
        CHECK(!m.Sample(T0, p));

        /* Sender restarted: ticks start over. Their counter wrapping is fine too. */
        Push(m, 1, 5000, T0);
        Push(m, 2, 1, T0 + Tick);
        m.Sample(T0 + Tick + RemoteMotion::DelayUs, p);
        CHECK(Near(p.pos[0], 2));
        m.Reset();
        Push(m, 1, 0xFFFFFFFFu, T0);
        Push(m, 2, 0, T0 + Tick);
        m.Sample(T0 + Tick / 2 + RemoteMotion::DelayUs, p);
        CHECK(Near(p.pos[0], 1.5));
    }
}

int main() {
    TestEmptyAndSingle();
    TestSteadyRun();
    TestJitterAndLoss();
    TestCoastThenStop();
    TestWarp();
    TestYawShortWay();
    TestUnwrappedYaw();
    TestBadInputAndRestart();
    std::printf("remote_motion: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
