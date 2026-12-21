# Link actor builder

Builds `Dm_AlbwLink`, the second Link the mod shows for every other player ([decision 0014](../../docs/decisions/0014-other-players-are-link.md)), from **your own copy** of BotW 1.0.0. The output is made of game data: never commit or share it.

```
pip install oead pycryptodome
python tools/link_actor/build_link_actor.py --nsp "<BotW 1.0.0>.nsp" --keys "%APPDATA%\Ryujinx\system\prod.keys" --out "%APPDATA%\Ryujinx\mods\contents\01007ef00011e000\albw-link\romfs"
```

Or from an extracted RomFS (Ryujinx: right-click the game, Extract Data, RomFS): `--romfs <folder>` instead of `--nsp` and `--keys`.

It writes three files under `--out`: the actor pack, `Actor/ActorInfo.product.sbyml` and `System/Resource/ResourceSizeTable.product.srsizetable`. To remove it, delete the `albw-link` mod folder.
