#!/usr/bin/env python3
"""GameCube ISO tool for the Strikers X360 port. Works only on the user's own disc.

  gc_iso.py info    <image.iso>              game id, revision, main.dol SHA-1
  gc_iso.py list    <image.iso>              FST listing (path, size)
  gc_iso.py extract <image.iso> <out_dir>    sys/ (boot.bin, bi2.bin, apploader.img, main.dol, fst.bin) + files/
Nothing written by this tool may be committed (GameData/ is in .gitignore).
"""
import hashlib, os, struct, sys, zlib

KNOWN_DOLS = {
    "6dc83dc91d0a5887f0056623498d4cbcd88bc463": "G4QP01 rev 0 (Europe, Mario Smash Football)",
    "376d699c99b6b0949abe1b4ceccefdef7828d2b5": "G4QE01 rev 0 (North America)",
    "d116f02b778a4f69725fd1c00656012d16ebf94a": "G4QJ01 rev 0 (Japan)",
}

def u32(b, o): return struct.unpack_from(">I", b, o)[0]


def fatx_name(name):
    """FATX (console) aceita nomes de até 42 caracteres: os maiores viram 33 caracteres + '~' + CRC32 do nome.
    A mesma regra está em Source/xenon/platform/xe_dvd.cpp (fatx_name); o jogo abre pelo FST e não vê o nome curto."""
    if len(name) <= 42:
        return name
    return name[:33] + "~%08X" % (zlib.crc32(name.encode("latin-1")) & 0xFFFFFFFF)

class Disc:
    def __init__(self, path):
        self.f = open(path, "rb")
        self.hdr = self.read(0, 0x440)
        self.game_id = self.hdr[:6].decode("ascii", "replace")
        self.disc_no, self.rev = self.hdr[6], self.hdr[7]
        self.title = self.hdr[0x20:0x400].split(b"\0")[0].decode("latin-1")
        self.dol_off, self.fst_off, self.fst_size = u32(self.hdr, 0x420), u32(self.hdr, 0x424), u32(self.hdr, 0x428)
    def read(self, off, n):
        self.f.seek(off); return self.f.read(n)
    def dol(self):
        h = self.read(self.dol_off, 0x100)
        offs = struct.unpack_from(">18I", h, 0); sizes = struct.unpack_from(">18I", h, 0x90)
        end = max([0x100] + [o + s for o, s in zip(offs, sizes) if s])
        return self.read(self.dol_off, end)
    def files(self):
        fst = self.read(self.fst_off, self.fst_size)
        n = u32(fst, 8); strtab = 12 * n
        def name(o): return fst[strtab + o: fst.index(b"\0", strtab + o)].decode("latin-1")
        out = []; stack = [(n, "")]
        i = 1
        while i < n:
            while stack and i >= stack[-1][0]: stack.pop()
            w0, w1, w2 = struct.unpack_from(">III", fst, 12 * i)
            nm = name(w0 & 0xFFFFFF); base = stack[-1][1] if stack else ""
            if w0 >> 24:
                stack.append((w2, base + nm + "/"))
            else:
                out.append((base + nm, w1, w2))
            i += 1
        return out, fst

def main():
    cmd, path = sys.argv[1], sys.argv[2]
    d = Disc(path)
    if cmd == "info":
        dol = d.dol(); h = hashlib.sha1(dol).hexdigest()
        print(f"game id {d.game_id}  disc {d.disc_no}  revision {d.rev}  title '{d.title}'")
        print(f"main.dol {len(dol)} bytes sha1 {h}  -> {KNOWN_DOLS.get(h, 'UNKNOWN')}")
        files, _ = d.files(); print(f"{len(files)} files, {sum(f[2] for f in files)} bytes")
    elif cmd == "list":
        for p, off, size in d.files()[0]: print(f"{size:10d}  {p}")
    elif cmd == "extract":
        out = sys.argv[3]; os.makedirs(os.path.join(out, "sys"), exist_ok=True)
        files, fst = d.files()
        bi2 = d.read(0x440, 0x2000); al_size = u32(d.read(0x2440 + 0x14, 4), 0) + u32(d.read(0x2440 + 0x18, 4), 0)
        for nm, data in (("boot.bin", d.hdr), ("bi2.bin", bi2), ("apploader.img", d.read(0x2440, 0x20 + al_size)),
                         ("main.dol", d.dol()), ("fst.bin", fst)):
            open(os.path.join(out, "sys", nm), "wb").write(data)
        for p, off, size in files:
            dst = os.path.join(out, "files", *[fatx_name(c) for c in p.split("/")]); os.makedirs(os.path.dirname(dst), exist_ok=True)
            with open(dst, "wb") as w:
                left = size
                d.f.seek(off)
                while left:
                    chunk = d.f.read(min(left, 1 << 22)); w.write(chunk); left -= len(chunk)
        print(f"extracted {len(files)} files to {out}")
    else:
        sys.exit(__doc__)

if __name__ == "__main__":
    main()
