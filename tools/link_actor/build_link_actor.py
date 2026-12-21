"""Build the "other player" Link actor from the player's own copy of the game.

The game has only one Link (the player, GameROMPlayer); spawning a second one breaks it. So, like other co-op mods,
we make a new actor from the player's own game files:

  Dm_AlbwLink = the paraglider's cutscene puppet (Dm_PlayerStole2: profile DemoNPC, AI DemoDummy, no physics)
                with Link's model list and our own list of single-clip animations from Link's animation file.

Having no physics, it goes where the mod writes its matrix, and it plays only the animations the mod asks for.

Output: a RomFS layer (Actor/Pack/Dm_AlbwLink.sbactorpack, Actor/ActorInfo.product.sbyml with the new entry, and
System/Resource/ResourceSizeTable.product.srsizetable with room for the new and bigger files: the game sizes each
file's load buffer from it, and a new actor pack without an entry never finished loading, 2026-12-21). Nothing here is ever committed or shared: it is made of game data, and each player builds their own.

Usage:
  python build_link_actor.py --nsp <BotW 1.0.0 .nsp> --keys <prod.keys> --out <mod dir>/romfs
  python build_link_actor.py --romfs <extracted romfs> --out <mod dir>/romfs
Needs: pip install oead pycryptodome   (pycryptodome only for --nsp)
"""
import argparse
import os
import struct
import sys
import zlib

import oead

ACTOR = 'Dm_AlbwLink'
USER = 'AlbwLink'  # model list / AS list name: our own, since the game caches resources by path
NEEDED = ['Actor/Pack/Dm_PlayerStole2.sbactorpack', 'Pack/TitleBG.pack', 'Actor/ActorInfo.product.sbyml',
          'System/Resource/ResourceSizeTable.product.srsizetable']
PLAYER_PACK = 'Actor/Pack/GameROMPlayer.sbactorpack'  # inside Pack/TitleBG.pack

# The animations the stand-in can play: AS name -> clip in Player_Animation. The client asks for these by name
# (client/source/program/albw_config.hpp); keep both lists in step.
CLIPS = {
    'Wait': 'Nml_Wait',
    'Walk': 'Nml_Move_Walk',
    'Run': 'Nml_Move_Run',
    'Dash': 'Nml_Move_Dash',
    'Jump': 'Nml_Wait_Jump',
    'Fall': 'Fall',
    'Glide': 'Float_Float_F',
    'SwimWait': 'Swim_Wait',
    'Swim': 'Swim_Move_Slow_F',
    'ClimbWait': 'Climb_Wall_Wait_FootL',
    'Climb': 'Climb_Wall_Move_U',
}


def read_inputs(args):
    if args.romfs:
        return {p: open(os.path.join(args.romfs, *p.split('/')), 'rb').read() for p in NEEDED}
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    import nsp_romfs
    rf = nsp_romfs.open_romfs(args.nsp, nsp_romfs.load_keys(args.keys))
    out = {}
    for p, doff, dsz in rf.walk():
        if p in NEEDED:
            out[p] = rf.read(doff, dsz)
    missing = set(NEEDED) - set(out)
    if missing:
        raise SystemExit(f'not in the game: {sorted(missing)}')
    return out


def pio(sarc, path):
    return oead.aamp.ParameterIO.from_binary(bytes(sarc.get_file(path).data))


def set_str(obj, key, value):
    old = obj.params[key].v
    obj.params[key] = oead.aamp.Parameter(type(old)(value) if not isinstance(old, str) else value)


RSTB_SLACK = 0x10000  # room added to each new or changed file's size (as other mods' table tools do)


def make_pack(stole, player):
    w = oead.SarcWriter.from_sarc(stole)
    w.files.clear()
    link = pio(stole, 'Actor/ActorLink/Dm_PlayerStole2.bxml')
    t = link.objects['LinkTarget']
    set_str(t, 'GParamUser', ACTOR)
    set_str(t, 'ModelUser', USER)
    set_str(t, 'ASUser', USER)
    set_str(t, 'ElinkUser', 'Dummy')  # (not the paraglider's air trails)
    gparam = pio(stole, 'Actor/GeneralParamList/Dm_PlayerStole2.bgparamlist')
    set_str(gparam.objects['Event'], 'VisibleOffActor1', '')  # (it hid the player's paraglider)
    w.files['Actor/AIProgram/DemoDummy.baiprog'] = bytes(stole.get_file('Actor/AIProgram/DemoDummy.baiprog').data)

    models = pio(player, 'Actor/ModelList/Player_Link.bmodellist')
    models.objects['Attention'].params['IsEnableAttention'] = oead.aamp.Parameter(False)  # (no Z-target / talk prompt)
    w.files[f'Actor/ModelList/{USER}.bmodellist'] = models.to_binary()

    # The player's own AS are decision trees fed by the player code; ours are one clip each.
    aslist = pio(player, 'Actor/ASList/Player.baslist')
    template = pio(player, 'Actor/AS/Player_SquatBowWait.bas')  # one element: TypeIndex 67, FileName, Morph
    defines = aslist.lists['ASDefines'].objects
    defines.clear()
    # The game finds AS names by binary search: keep the defines sorted.
    for i, name in enumerate(sorted(CLIPS, key=lambda n: n.encode())):
        el = template.lists['Elements'].lists['Element0'].objects['Parameters']
        el.params['FileName'] = oead.aamp.Parameter(oead.FixedSafeString64(CLIPS[name]))
        w.files[f'Actor/AS/{USER}_{name}.bas'] = template.to_binary()
        d = oead.aamp.ParameterObject()
        d.params['Name'] = oead.aamp.Parameter(oead.FixedSafeString64(name))
        d.params['Filename'] = oead.aamp.Parameter(oead.FixedSafeString64(f'{USER}_{name}'))
        defines[f'ASDefine_{i}'] = d
    w.files[f'Actor/ASList/{USER}.baslist'] = aslist.to_binary()

    w.files[f'Actor/ActorLink/{ACTOR}.bxml'] = link.to_binary()
    w.files[f'Actor/GeneralParamList/{ACTOR}.bgparamlist'] = gparam.to_binary()
    _, data = w.write()
    sizes = {f'Actor/Pack/{ACTOR}.bactorpack': len(data)}
    sizes.update({name: len(bytes(d)) for name, d in w.files.items()})
    return oead.yaz0.compress(data), sizes


def make_actor_info(raw):
    info = oead.byml.from_binary(oead.yaz0.decompress(raw))
    actors = list(info['Actors'])
    byname = {str(a['name']): a for a in actors}
    if ACTOR in byname:
        raise SystemExit(f'{ACTOR} is already in this ActorInfo (built over a modded one?)')
    player = byname['GameROMPlayer']
    e = oead.byml.Hash(dict(byname['Dm_PlayerStole2']))
    e['name'] = ACTOR
    del e['elink']
    e['bfres'] = player['bfres']
    e['mainModel'] = player['mainModel']
    for k in ('aabbMin', 'aabbMax', 'boundingForTraverse', 'instSize'):
        e[k] = player[k]
    # Without it the game deletes the actor ~60 m from the player; 99999 is the game's own "never".
    e['traverseDist'] = oead.F32(99999.0)
    rows = [(zlib.crc32(str(a['name']).encode()), a) for a in actors] + [(zlib.crc32(ACTOR.encode()), e)]
    rows.sort(key=lambda r: r[0])
    info['Actors'] = oead.byml.Array([a for _, a in rows])
    info['Hashes'] = oead.byml.Array([oead.U32(h) if h > 0x7FFFFFFF else oead.S32(h) for h, _ in rows])
    return oead.yaz0.compress(oead.byml.to_binary(info, big_endian=False, version=2))


def set_rstb_entries(raw, sizes):
    """Set entries in the (Switch, little-endian) ResourceSizeTable: path (without the s of a compressed file) -> size."""
    data = oead.yaz0.decompress(raw) if raw[:4] == b'Yaz0' else raw
    magic, ncrc, nname = struct.unpack_from('<4sII', data, 0)
    assert magic == b'RSTB', magic
    crcs = [struct.unpack_from('<II', data, 12 + 8 * i) for i in range(ncrc)]
    off = 12 + 8 * ncrc
    names = [data[off + 132 * i:off + 132 * (i + 1)] for i in range(nname)]
    named = {n[:128].rstrip(b'\0').decode(): i for i, n in enumerate(names)}
    table = dict(crcs)
    for path, size in sizes.items():
        size = (size + RSTB_SLACK + 31) & ~31
        if path in named:  # (a name the crc table can't hold: crc collision)
            i = named[path]
            names[i] = names[i][:128] + struct.pack('<I', max(size, struct.unpack_from('<I', names[i], 128)[0]))
        else:
            h = zlib.crc32(path.encode())
            table[h] = max(size, table.get(h, 0))
    crcs = sorted(table.items())
    out = struct.pack('<4sII', b'RSTB', len(crcs), len(names)) + b''.join(struct.pack('<II', *c) for c in crcs) \
        + b''.join(names)
    return oead.yaz0.compress(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--nsp')
    ap.add_argument('--keys')
    ap.add_argument('--romfs')
    ap.add_argument('--out', required=True, help='the RomFS folder of a mod, e.g. .../01007ef00011e000/albw-link/romfs')
    args = ap.parse_args()
    if not args.romfs and not (args.nsp and args.keys):
        ap.error('give --romfs, or --nsp and --keys')
    files = read_inputs(args)
    stole = oead.Sarc(oead.yaz0.decompress(files['Actor/Pack/Dm_PlayerStole2.sbactorpack']))
    title_bg = oead.Sarc(files['Pack/TitleBG.pack'])
    player = oead.Sarc(oead.yaz0.decompress(bytes(title_bg.get_file(PLAYER_PACK).data)))

    pack, sizes = make_pack(stole, player)
    info = make_actor_info(files['Actor/ActorInfo.product.sbyml'])
    sizes['Actor/ActorInfo.product.byml'] = len(oead.yaz0.decompress(info))
    out = {
        f'Actor/Pack/{ACTOR}.sbactorpack': pack,
        'Actor/ActorInfo.product.sbyml': info,
        'System/Resource/ResourceSizeTable.product.srsizetable': set_rstb_entries(
            files['System/Resource/ResourceSizeTable.product.srsizetable'], sizes),
    }
    for rel, data in out.items():
        dst = os.path.join(args.out, *rel.split('/'))
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(dst, 'wb') as f:
            f.write(data)
        print(f'wrote {rel} ({len(data)} bytes)')


if __name__ == '__main__':
    main()
