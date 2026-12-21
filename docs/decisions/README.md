# Decision records

Every significant technical choice gets a short record here: what we decided, why, and what we gave up. When something breaks months from now, this is where you find out *why* it was built that way before changing it.

- One file per decision, numbered: `NNNN-short-title.md`. Copy `template.md`.
- Never rewrite an accepted record. If a decision changes, write a new one and mark the old one **Superseded by NNNN**.

| # | Decision | Status |
|---|----------|--------|
| [0001](0001-exlaunch-for-code-injection.md) | Use exlaunch for code injection | Accepted |
| [0002](0002-target-botw-1-6-0.md) | Target BotW 1.6.0 only | Superseded by 0009 |
| [0003](0003-udp-relay-server.md) | Dumb UDP relay server in Python | Accepted |
| [0004](0004-network-thread-and-inline-hooks.md) | Network on its own thread; read-only inline hooks | Accepted; player hook partly superseded by 0007 |
| [0005](0005-gpl-v2-license.md) | GPLv2 for the whole repo | Accepted |
| [0006](0006-config-file-on-sd-card.md) | Player settings from an INI file on the SD card | Accepted |
| [0007](0007-read-player-via-playerinfo.md) | Read the player from the PlayerInfo pointer chain on the network thread | Accepted (offsets pending verification) |
| [0009](0009-target-botw-1-0-0.md) | Target BotW 1.0.0 (no update) instead of 1.6.0 | Accepted |
| [0010](0010-in-game-player-scan.md) | Find the 1.0.0 player pointer with an in-game scan | Accepted |
| [0011](0011-look-up-socket-functions-at-runtime.md) | Look up socket functions at runtime instead of importing them | Accepted |
| [0012](0012-smooth-remote-players.md) | Show remote players 100 ms in the past and blend between states | Accepted |
| [0013](0013-npc-stand-ins-for-remote-players.md) | Show other players as a spawned NPC moved through its character controller | Superseded by 0014 |
| [0014](0014-other-players-are-link.md) | Show every other player as Link, built from the player's own game files | Accepted |
