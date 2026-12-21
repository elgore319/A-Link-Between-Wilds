"""Read files out of a game's RomFS straight from its .nsp, with the user's own keys.

python nsp_romfs.py <game.nsp> <prod.keys> <out dir> <romfs path>...   (paths like Actor/ActorInfo.product.sbyml)
python nsp_romfs.py <game.nsp> <prod.keys> --list <prefix>
Needs pycryptodome.
"""
import os, struct, sys
from Crypto.Cipher import AES
from Crypto.Util import Counter


def load_keys(path):
    keys = {}
    for line in open(path, encoding='utf-8', errors='ignore'):
        if '=' in line:
            k, v = line.split('=', 1)
            try:
                keys[k.strip()] = bytes.fromhex(v.strip())
            except ValueError:
                pass
    return keys


def pfs0(f, base=0):
    f.seek(base)
    magic, n, strsz, _ = struct.unpack('<4sIII', f.read(16))
    assert magic == b'PFS0', magic
    ents = [struct.unpack('<QQII', f.read(24)) for _ in range(n)]
    strs = f.read(strsz)
    data = base + 16 + 24 * n + strsz
    out = {}
    for off, size, so, _ in ents:
        name = strs[so:strs.index(b'\0', so)].decode()
        out[name] = (data + off, size)
    return out


def gf_mul(t):  # XTS tweak update (little-endian GF(2^128))
    v = int.from_bytes(t, 'little') << 1
    if v >> 128:
        v = (v & ((1 << 128) - 1)) ^ 0x87
    return v.to_bytes(16, 'little')


def xts_decrypt(data, key, sector0=0, sector_size=0x200):
    k1, k2 = AES.new(key[:16], AES.MODE_ECB), AES.new(key[16:], AES.MODE_ECB)
    out = bytearray()
    for s in range(len(data) // sector_size):
        t = k2.encrypt((sector0 + s).to_bytes(16, 'big'))
        blk = data[s * sector_size:(s + 1) * sector_size]
        for i in range(0, sector_size, 16):
            x = bytes(a ^ b for a, b in zip(blk[i:i + 16], t))
            out += bytes(a ^ b for a, b in zip(k1.decrypt(x), t))
            t = gf_mul(t)
    return bytes(out)


class Section:
    """A decrypted view of one AES-CTR NCA section."""
    def __init__(self, f, nca_off, start, key, ctr_hi):
        self.f, self.abs, self.key, self.ctr_hi = f, nca_off + start, key, ctr_hi
        self.start = start  # offset of the section in the NCA: the counter counts from the NCA start

    def read(self, off, size):
        a = (off // 16) * 16
        b = ((off + size + 15) // 16) * 16
        self.f.seek(self.abs + a)
        raw = self.f.read(b - a)
        ctr = Counter.new(64, prefix=self.ctr_hi, initial_value=(self.start + a) >> 4)
        dec = AES.new(self.key, AES.MODE_CTR, counter=ctr).decrypt(raw)
        return dec[off - a:off - a + size]


class RomFS:
    def __init__(self, sec, base):
        self.sec, self.base = sec, base
        h = struct.unpack('<11Q', sec.read(base, 0x58))
        (_, _, _, self.dmo, self.dms, _, _, self.fmo, self.fms, self.data) = h[:10]
        self.dirs = sec.read(base + self.dmo, self.dms)
        self.files = sec.read(base + self.fmo, self.fms)

    def walk(self, d=0, prefix=''):
        parent, sib, child, file, _, nl = struct.unpack_from('<6I', self.dirs, d)
        f = file
        while f != 0xFFFFFFFF:
            fp, fs, doff, dsz, _, fnl = struct.unpack_from('<IIQQII', self.files, f)
            name = self.files[f + 32:f + 32 + fnl].decode()
            yield prefix + name, doff, dsz
            f = fs
        c = child
        while c != 0xFFFFFFFF:
            _, csib, _, _, _, cnl = struct.unpack_from('<6I', self.dirs, c)
            cname = self.dirs[c + 24:c + 24 + cnl].decode()
            yield from self.walk(c, prefix + cname + '/')
            c = csib

    def read(self, doff, dsz):
        return self.sec.read(self.base + self.data + doff, dsz)


def open_romfs(nsp, keys):
    f = open(nsp, 'rb')
    ents = pfs0(f)
    tik = next(n for n in ents if n.endswith('.tik'))
    o, _ = ents[tik]
    f.seek(o + 0x180); enc_title_key = f.read(16)
    f.seek(o + 0x2A0); rights_id = f.read(16)
    best = None
    for name, (o, size) in ents.items():
        if not name.endswith('.nca'):
            continue
        f.seek(o); hdr = xts_decrypt(f.read(0xC00), keys['header_key'])
        if hdr[0x200:0x204] != b'NCA3' or hdr[0x205] != 0:  # program content
            continue
        if best is None or size > best[2]:
            best = (name, o, size, hdr)
    name, nca_off, _, hdr = best
    gen = max(hdr[0x206], hdr[0x220]); gen = gen - 1 if gen else 0
    title_key = AES.new(keys['titlekek_%02x' % gen], AES.MODE_ECB).decrypt(enc_title_key)
    assert hdr[0x230:0x240] == rights_id, 'ticket does not match'
    for i in range(4):
        start, end = struct.unpack_from('<II', hdr, 0x240 + 0x10 * i)
        if end == 0:
            continue
        fsh = hdr[0x400 + 0x200 * i:0x600 + 0x200 * i]
        if fsh[2] != 0 or fsh[4] != 3:  # RomFS, AES-CTR
            continue
        assert fsh[8:12] == b'IVFC'
        lvl_off, lvl_sz = struct.unpack_from('<QQ', fsh, 0x8 + 0x10 + 5 * 0x18)
        ctr_hi = fsh[0x140:0x148][::-1]
        sec = Section(f, nca_off, start * 0x200, title_key, ctr_hi)
        return RomFS(sec, lvl_off)
    raise SystemExit('no RomFS section')


if __name__ == '__main__':
    nsp, keyfile, out = sys.argv[1:4]
    rf = open_romfs(nsp, load_keys(keyfile))
    if out == '--list':
        pre = sys.argv[4] if len(sys.argv) > 4 else ''
        for p, _, sz in rf.walk():
            if p.startswith(pre):
                print(sz, p)
        sys.exit()
    want = set(sys.argv[4:])
    for p, doff, dsz in rf.walk():
        if p in want:
            dst = os.path.join(out, *p.split('/'))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            open(dst, 'wb').write(rf.read(doff, dsz))
            print('wrote', p, dsz)
            want.discard(p)
    for p in want:
        print('not found', p)
