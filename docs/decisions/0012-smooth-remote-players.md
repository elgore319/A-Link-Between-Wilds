# 0012. Show remote players 100 ms in the past and blend between states

- **Date:** 2026-12-20
- **Status:** Accepted (host-tested, and receiving works in-game; not yet drawn)

## Context
Milestone 3 draws other players. Their states arrive 20 times a second, with uneven delays and some loss, while the game draws 30 frames a second. Using the newest state directly would make them stutter.

## Decision
- `net/remote_motion.hpp` keeps the last 16 states per player and shows each player **100 ms (two sends) in the past**, blending position and yaw between the two states around that moment. One lost or late packet doesn't show.
- States are spaced by the sender's `game_tick`, not by arrival, and pulled 10% towards the arrival time on each packet so the clocks can't drift apart. This fixes `game_tick` as **20 Hz ticks**, which is what the module and the fake client already send, so the protocol version doesn't change.
- With nothing newer, a player coasts at their last velocity for up to 200 ms, then stands still. After 3 s without a state, the pose is marked not fresh (for example, they're on a loading screen).
- A move of more than 10 units plus 100 units per second is a **warp**: the player jumps there and doesn't slide across the map.
- Received values that aren't finite or are outside the map are dropped, so a bad packet can't reach the game. A facing angle outside one turn is wrapped, not dropped.

## Consequences
- Everyone is seen 100 ms plus the network delay late. That's fine for walking around together; combat between players may need something better.
- If the send rate ever changes, or a per-frame hook starts filling `game_tick`, the tick length has to change with it.
