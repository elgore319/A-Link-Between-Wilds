# Roadmap

Milestones are tracked as GitHub issues/milestones; this file is the overview. Update it when a milestone lands or plans change.

## M1: Network layer ✅ (code complete, awaiting in-game test)
- [x] Wire protocol (`protocol/`)
- [x] Relay server with join/leave/timeout, tests
- [x] Fake client for testing
- [x] Switch module: socket setup, join, 20 Hz state stream, test pattern
- [ ] Confirm the module loads in Ryujinx and joins the server

## M2: Real player data
- [x] Detect the game build at startup and only touch game memory on 1.0.0 ([decision 0009](decisions/0009-target-botw-1-0-0.md))
- [x] Module-side scan that finds `PlayerInfo::sInstance` on 1.0.0 by itself ([decision 0010](decisions/0010-in-game-player-scan.md)): found `main+0x22B2C10` → `+0x60` → `+0x398`, same field offsets as 1.6.0 ([offsets log](research/offsets-log.md))
- [x] Read position/rotation from the `PlayerInfo` pointer chain, no per-frame function needed ([decision 0007](decisions/0007-read-player-via-playerinfo.md))
- [ ] Module sends real position (1.0.0 offsets wired in; awaiting in-game check)
- [x] Read server address/name from a config file instead of compiling them in ([configuration](configuration.md); awaiting in-game test)

## M3: See each other
- [x] Find the 1.0.0 actor-spawning functions ([offsets log](research/offsets-log.md))
- [x] Hook a once-per-frame function on the game's main thread (controller update, ~30 calls/s)
- [x] Spawn a test actor from the mod (an apple appeared next to Link, 2026-12-20)
- [x] Spawn a stand-in actor for each remote player ([decision 0013](decisions/0013-npc-stand-ins-for-remote-players.md); a travelling Hylian)
- [x] Smooth remote players' movement from network state ([decision 0012](decisions/0012-smooth-remote-players.md); host-tested)
- [x] Drive the stand-in actor from the smoothed state (fake player tested 2026-12-21)
- [x] Remove a stand-in when its player leaves (`BaseProc::deleteLater`, tested 2026-12-21)
- [x] Idle / walk / run animation on stand-ins (2026-12-21)
- [ ] Two real players on two machines
- [ ] Handle area/map changes and loading screens

## M4: Look right
- [ ] Sync animation state, equipment
- [ ] Gliding/climbing/swimming/riding

## Later ideas
Shared enemies, item drops, combat damage, shared world state (shrines, towers), in-game player list.
