# 0014. Show every other player as Link, built from the player's own game files

- **Date:** 2026-12-21
- **Status:** Accepted (spawned, moved and animated in-game; clothes and name bar to come). Replaces the NPC choice in [0013](0013-npc-stand-ins-for-remote-players.md).

## Context
Decision 0013 showed other players as a travelling Hylian NPC. Lee's rule (2026-12-21): every player is Link, since he is the only character with all the animations a player needs, and a name bar above each head tells them apart.

The game has exactly one Link actor, `GameROMPlayer`, and it is the player: the only other actor using Link's resources is the pause-menu figure. Spawning a second player actor isn't an option. Other BotW co-op mods (for example SavageWind-Coop's `Co-op/build_overlay.py`, MIT) make a new actor instead.

## Decision
- `tools/link_actor/build_link_actor.py` builds **`Dm_AlbwLink`** from the player's own game files: the paraglider's cutscene puppet `Dm_PlayerStole2` (profile DemoNPC, AI DemoDummy, no physics) with Link's model list, and an AS list of single-clip animations (`Wait`, `Walk`, `Run`, `Dash`, `Jump`, `Fall`, `Glide`, `SwimWait`, `Swim`, `ClimbWait`, `Climb`) from Link's own `Player_Animation`.
- It writes a RomFS layer: the new actor pack, `ActorInfo` with the new entry (Link's model, bounds and heap size; `traverseDist` 99999 so it isn't culled at 60 m), and `ResourceSizeTable` entries for every new or bigger file (size + 64 KB). Without those entries the pack never finished loading.
- The files come straight from the user's `.nsp` with their own `prod.keys` (`tools/nsp_romfs.py`), or from an extracted RomFS. **Nothing from the game is ever committed or shared**; each player builds their own.
- Having no physics, the puppet goes where the mod writes `Actor::mMtx`. Link's model has two body AS slots (0: legs and root, 1: spine up); the client plays the same AS on both, started together.

## Consequences
- Setup gains a step: building the RomFS mod. It needs Python with `oead` (and `pycryptodome` for reading the `.nsp`). The installer should run it.
- The second Link wears only underwear until his clothes are added. Armor is separate models on the real player; other mods use one puppet per armor piece.
- A mod that also changes `ActorInfo.product.sbyml` or the size table conflicts with ours; building over the modded files instead would fix that later.
- The NPC code paths (character controller moves) stay for other actors, but no NPC is used for players.
