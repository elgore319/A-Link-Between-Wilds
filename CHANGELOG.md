# Changelog

All notable changes to this project. Format based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Protocol version changes are always called out.

## [Unreleased]

### Added
- **Other players now appear as Link** (decision 0014): `tools/link_actor/build_link_actor.py` builds a second Link actor from the player's own game files as a Ryujinx RomFS mod, and the client spawns it, moves it and plays Link's walk / run animations on both body slots ([report](docs/test-reports/2026-12-21_134319-m1.md)). No clothes or name bar yet.
- **Other players are now visible** (M3, decision 0013): each one within 400 units appears as a travelling Hylian (`Npc_Road_001`) that follows their smoothed position and facing. Tested in-game with the fake client ([report](docs/test-reports/2026-12-21_002708-m1.md)). Spawned actors are moved through their character controller or rigid body (`game/actor_spawn.cpp`), since the game copies `Actor::mMtx` back from physics every frame. Stand-ins play their own idle, walk or run animation by their player's speed ([report](docs/test-reports/2026-12-21_004627-m1.md)). A stand-in is removed when its player leaves or goes over 600 units away ([report](docs/test-reports/2026-12-21_003706-m1.md)) ([follow test](docs/test-reports/2026-12-21_002100-follow.md)).
- M3 groundwork, tested in-game on 1.0.0: a hook on the game's controller update (main+0xA30964), which runs once per frame on `MainThread`, and a test-only spawn (`TrySpawnTest`) that made an apple appear next to Link ([report](docs/test-reports/2026-12-20_161741-m1.md)).

### Fixed
- Module no longer aborts the game at boot (first in-game tests, BotW 1.0.0 on Ryujinx 1.1.1380). `nn::os::CreateThread` aliases the thread stack with `svcMapMemory`, which only accepts heap memory, but the stack was a static array in the module's `.bss`; 64 failed `MapMemory` calls, then an assertion abort. The stack (and the socket pool, with a `.bss` fallback) now come from the game's allocator: on 1.0.0 the main executable defines `aligned_alloc`/`malloc` and nnSdk only imports them; the module's own `malloc` is exlaunch's fake heap. Exports are found by reading each module's dynamic symbol table from its MOD0 header (`program/game/symbols.hpp`), since `exl::reloc::GetSymbol` found nothing on 1.0.0's old rtld. Because the game's heap isn't ready at load or at `nnMain`, the network thread now starts from a hook on `nn::os::CreateThread`, just before the game creates its first thread.
- `main.npdm` (built from `client/config.json`) didn't match BotW 1.0.0's own: exlaunch's example title ID (`0100801011c3e000`, not `01007ef00011e000`) and a 39-bit address space (type 3), where 1.0.0's original npdm uses 36-bit (type 1). The old SDK misbehaves in the larger layout (run 3: a stack address truncated to 32 bits reached an IPC call). Both now match the original; priority 44, core 0 and the 1 MiB main stack already did.
- The player scan's thread had the same `.bss` stack as the network thread. It now takes its stack from the game heap and starts alongside the network thread (from the `nn::os::CreateThread` hook).

### Changed
- **Target game is now BotW 1.0.0 with no update, not 1.6.0** (decision 0009, supersedes 0002). README, guides, research notes and the offsets log updated; 1.6.0 addresses are kept as porting references only. The 1.0.0 player offsets still have to be found (see `docs/finding-offsets.md` §4).
- `test-m1` reports the game version (Ryujinx's and the module's) and warns when an update is installed.

### Added
- Research: the 1.0.0 addresses of the game's actor-spawning functions (`ActorCreator::requestCreateActor` and related), found by static analysis and recorded in the offsets log and `game_offsets.hpp`. Nothing calls them yet. The same analysis confirms `PlayerInfo::mPlayerPos` (+0x88) and `Actor::mMtx` (+0x398) on 1.0.0.
- Smooth movement for remote players (first part of M3): `net/remote_motion.hpp` shows each player 100 ms in the past and blends between states, hides jitter and single lost packets, jumps on warps, and drops impossible values. Facing angles of any number of turns are wrapped (the first in-game run froze a player whose angle passed 100 radians). `Client::GetRemotePose()` returns the pose for any frame; the 30 s status log now lists where other players are. Nothing is drawn yet. Decision 0012; host tests in `client/tests/test_remote_motion.cpp`. Protocol layout and version unchanged; `game_tick` is now documented as 20 Hz ticks.
- First-test polish:
  - The module finds the `nn::socket` functions in the game at runtime, trying each SDK spelling, instead of importing guessed names (decision 0011). A missing or misnamed function now logs `[albw] networking off: ...` plus the names the game does export, and the game keeps running, where before it would have crashed with no log line. IP and port are converted by our own tested code. Host tests in `client/tests/test_elf_symbols.cpp`, run in CI.
  - Clearer network log: each step is logged, a hint after 10 unanswered HELLOs, readable reject reasons, `Send()` errors (rate-limited), and a `[albw] status:` heartbeat every 30 s.
  - `test-m1.ps1` pre-flight checks: switches a selected BotW title update to "No Update" and re-enables the mod if it's off in Ryujinx's mod manager (both asked first, with backups), copies the default `config.ini` to Ryujinx's SD card if there is none, and warns about other BotW code mods. Results go in the report.
  - `test-m1.ps1` shows `[albw]` lines live, reuses a server already on the port, checks the server actually started, finds Ryujinx logs next to a running `Ryujinx.exe` too, waits for the heartbeat after joining, and has new verdicts: `CRASH` (with the last `[albw]` line) and `NETWORK OFF`. `-Yes` answers its questions for you.
  - Server: a plain message when the port is already taken, and a "still waiting" reminder every minute while nobody is connected. Tests added.
  - CI: parses every `.ps1` with Windows PowerShell 5.1 and dry-runs `test-m1.ps1 -InstallOnly` against a fake Ryujinx folder.
- In-game player scan (decision 0010): the module searches memory for the pointer to Link's position and logs one `scan RESULT` line with the values for `game_offsets.hpp`, picked by watching which candidate moves while you run. Read-only, checked reads, low-priority thread; `RunPlayerScan` in `albw_config.hpp`. Double-click `tools/windows/find-link.bat` (`test-m1.ps1 -Scan`) to run it and get a report. Host tests in `client/tests/test_player_scan.cpp`, run in CI.
- Startup game version check: the module reads the main executable's build ID and only hooks or reads the game on 1.0.0; on other builds it logs why and sends the test pattern. Host unit tests in `client/tests/test_build_id.cpp`, run in CI.
- Module reads the real player position and yaw from the `PlayerInfo` pointer chain instead of sending the test pattern. On 1.0.0: `main+0x22B2C10` -> `+0x60` -> matrix at `+0x398`, found by the in-game player scan on 2026-12-09 (the global differs from 1.6.0's `0x2CA1140`; both field offsets match). Every pointer is checked against the memory map and every sample is sanity-checked; it stops sending while there's no player and logs its readings every 5 s for verification. Decision 0007; host tests in `client/tests/test_player_math.cpp`. The scan is now off (`RunPlayerScan = false`).
- Research: `docs/research/decomp-mapping.md` maps the BotW decomp (1.5.0) to 1.6.0. Player position candidates via the `PlayerInfo` singleton (main+0x2CA1140 → +0x60 → matrix at +0x398) and M3 spawn functions, logged as 🔍 in the offsets log, with in-game verification steps.
- Module reads server IP, port and player name from `sd:/albw/config.ini` at startup, falling back to the compiled-in defaults per setting; example file in `client/sdcard/albw/`, docs in `docs/configuration.md`, decision 0006. Can be compiled out with `UseConfigFile = false`.
- Host-side unit tests for the config parser (`client/tests/`), run in CI with sanitizers.
- `tools/windows/test-m1.ps1` (+ `.bat` wrapper): one-command in-game test on Windows/Ryujinx that installs the build, enables guest logs, starts the server, watches logs and writes a report to `docs/test-reports/`.
- Wire protocol v1 shared between client and server (`protocol/albw_protocol.h`, `server/protocol.py`).
- UDP relay server with join/reject, state relay, stale-packet dropping, ping/pong, timeouts and 14 tests.
- `tools/fake_client.py` test player.
- Switch module built on exlaunch (upstream `f9f4b0dd`): network thread, server join, 20 Hz state stream, test pattern until game offsets are known, inline player-update hook ready for offsets.
- CI: server tests, protocol layout check, Switch module build with downloadable artifacts.
- Docs: README, protocol spec, offset-finding guide, research log, roadmap, decision records 0001–0005.

### Changed
- `test-m1.ps1` keeps watching after the module joins until it also logs a player position (load a save), and reports "Player found in memory" as an extra, non-verdict check.
