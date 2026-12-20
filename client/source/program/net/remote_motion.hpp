#pragma once

/*
 * A Link Between Wilds - smooth movement for one remote player (decision 0012).
 *
 * States arrive about SendRateHz times a second, unevenly. This keeps the last
 * few and answers "where is this player now?" for any frame, by showing the
 * player a little in the past and blending between the two states around that
 * moment.
 *
 * No Switch/SDK dependencies (no nn::, no libc/libm); tested on the host in
 * client/tests/test_remote_motion.cpp. Times are microseconds on any local
 * clock that only goes forward.
 */

#include <stddef.h>
#include <stdint.h>

#include "program/game/player_math.hpp"

namespace albw::net {

    struct RemotePose {
        float pos[3] = {};
        float yaw = 0;      /* radians, (-pi, pi] */
        bool  fresh = false; /* false: nothing heard for StaleUs, e.g. they're loading */
    };

    class RemoteMotion {
        public:
            static constexpr int     Capacity   = 16;
            /* How far in the past we show players: two sends, so one lost or late packet is hidden. */
            static constexpr int64_t DelayUs      = 100000;
            /* Past the newest state, keep going at its velocity for at most this long, then stop. */
            static constexpr int64_t ExtrapolateUs = 200000;
            static constexpr int64_t StaleUs      = 3000000;
            /* If arrival and the sender's clock disagree by more than this, start over from arrival. */
            static constexpr int64_t ResyncUs     = 250000;
            /* Moves faster than this are warps (shrine, travel, respawn): jump, don't slide. */
            static constexpr float   WarpBase     = 10.0f;   /* units */
            static constexpr float   WarpSpeed    = 100.0f;  /* units per second */

            /* Senders may count full turns instead of wrapping, so allow plenty. */
            static constexpr float   MaxAbsYaw    = 1000000.0f;

            void Reset() { m_count = 0; }

            /*
             * Adds a received state. `tick` is the sender's game_tick, which advances
             * once every `tick_us`. Returns false, changing nothing, for values that
             * can't be a real position.
             */
            bool Push(const float pos[3], float yaw, const float vel[3],
                      uint32_t tick, int64_t tick_us, int64_t now_us) {
                using namespace game::math;
                for (int i = 0; i < 3; i++) {
                    if (!IsFinite(pos[i]) || !IsFinite(vel[i]) || Abs(pos[i]) > game::MaxAbsCoord)
                        return false;
                }
                if (!IsFinite(yaw) || Abs(yaw) > MaxAbsYaw)
                    return false;

                Snapshot s;
                for (int i = 0; i < 3; i++) { s.pos[i] = pos[i]; s.vel[i] = vel[i]; }
                s.yaw = Wrap(yaw);
                s.tick = tick;
                s.time_us = now_us;

                if (m_count > 0) {
                    const Snapshot& prev = At(m_count - 1);
                    const int32_t ticks = static_cast<int32_t>(tick - prev.tick);
                    if (ticks == 0)
                        return true;   /* same sample again */
                    /* Space states by the sender's clock rather than by arrival, so network
                       jitter doesn't show. Drift a tenth of the way to the arrival time each
                       packet, so the two clocks can't wander apart. */
                    const int64_t predicted = prev.time_us + ticks * tick_us;
                    const int64_t error = now_us - predicted;
                    if (ticks > 0 && error > -ResyncUs && error < ResyncUs)
                        s.time_us = predicted + error / 10;
                    if (s.time_us <= prev.time_us)
                        s.time_us = prev.time_us + 1;
                }

                if (m_count == Capacity) {
                    m_first = (m_first + 1) % Capacity;
                    m_count--;
                }
                At(m_count++) = s;
                m_last_arrival_us = now_us;
                return true;
            }

            /* Where to draw the player at `now_us`. False if nothing was received yet. */
            bool Sample(int64_t now_us, RemotePose& out) const {
                if (m_count == 0)
                    return false;
                out.fresh = now_us - m_last_arrival_us < StaleUs;

                const int64_t t = now_us - DelayUs;
                if (t <= At(0).time_us) {
                    Copy(At(0), out);
                    return true;
                }
                for (int i = m_count - 1; i > 0; i--) {
                    const Snapshot& a = At(i - 1);
                    const Snapshot& b = At(i);
                    if (t >= b.time_us)
                        break;
                    if (t < a.time_us)
                        continue;
                    if (IsWarp(a, b)) {
                        Copy(a, out);
                        return true;
                    }
                    const float f = static_cast<float>(t - a.time_us) / static_cast<float>(b.time_us - a.time_us);
                    for (int k = 0; k < 3; k++)
                        out.pos[k] = a.pos[k] + (b.pos[k] - a.pos[k]) * f;
                    out.yaw = Wrap(a.yaw + Wrap(b.yaw - a.yaw) * f);   /* the short way round */
                    return true;
                }

                /* Nothing newer yet: coast briefly. A velocity too fast to be real is a warp's. */
                const Snapshot& last = At(m_count - 1);
                Copy(last, out);
                float speed2 = 0;
                for (int k = 0; k < 3; k++) speed2 += last.vel[k] * last.vel[k];
                if (speed2 < WarpSpeed * WarpSpeed) {
                    int64_t ahead = t - last.time_us;
                    if (ahead > ExtrapolateUs) ahead = ExtrapolateUs;
                    for (int k = 0; k < 3; k++)
                        out.pos[k] += last.vel[k] * (static_cast<float>(ahead) / 1000000.0f);
                }
                return true;
            }

        private:
            struct Snapshot {
                float    pos[3] = {};
                float    vel[3] = {};
                float    yaw = 0;
                uint32_t tick = 0;
                int64_t  time_us = 0;
            };

            Snapshot&       At(int i)       { return m_ring[(m_first + i) % Capacity]; }
            const Snapshot& At(int i) const { return m_ring[(m_first + i) % Capacity]; }

            static void Copy(const Snapshot& s, RemotePose& out) {
                for (int k = 0; k < 3; k++) out.pos[k] = s.pos[k];
                out.yaw = s.yaw;
            }

            /* To (-pi, pi]. Takes whole turns off in one step; Push() keeps the count in range. */
            static float Wrap(float a) {
                constexpr double Turn = 6.283185307179586;
                const double turns = a / Turn;
                const int64_t whole = static_cast<int64_t>(turns + (turns < 0 ? -0.5 : 0.5));
                float r = static_cast<float>(a - static_cast<double>(whole) * Turn);
                if (r > game::math::Pi)   r -= 2 * game::math::Pi;
                if (r <= -game::math::Pi) r += 2 * game::math::Pi;
                return r;
            }

            static bool IsWarp(const Snapshot& a, const Snapshot& b) {
                float d2 = 0;
                for (int k = 0; k < 3; k++) d2 += (b.pos[k] - a.pos[k]) * (b.pos[k] - a.pos[k]);
                const float limit = WarpBase + WarpSpeed * (static_cast<float>(b.time_us - a.time_us) / 1000000.0f);
                return d2 > limit * limit;
            }

            Snapshot m_ring[Capacity];
            int      m_first = 0;
            int      m_count = 0;
            int64_t  m_last_arrival_us = 0;
    };
}
