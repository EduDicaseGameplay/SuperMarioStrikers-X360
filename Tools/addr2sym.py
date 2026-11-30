#!/usr/bin/env python3
"""Traduz endereços do log do port (ex.: "tomada em 8204A1C0") em função + objeto, pelo mapa do link.

  python -I Tools/addr2sym.py 8204A1C0 [82100000 ...]
  python -I Tools/addr2sym.py --log Tests/evidence/boot08/strikers.log   (todos os endereços de 8 dígitos do log)

Lê Builds/xex/strikers.map (link /MAP). Mostra o símbolo de endereço mais próximo abaixo, legível pelo undname do XDK.
"""
import bisect, os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MAP = os.path.join(ROOT, "Builds", "xex", "strikers.map")
UNDNAME = os.path.join(os.environ.get("XEDK", ""), "bin", "win32", "undname.exe")
# " 0001:00012340       ?f@@YAXXZ                  82012340 f   obj.obj"
LINE = re.compile(r"^\s*[0-9a-fA-F]{4}:[0-9a-fA-F]{8}\s+(\S+)\s+([0-9a-fA-F]{8})\s+(?:f\s+)?(?:i\s+)?(\S+)\s*$")


def load():
    syms = []
    for line in open(MAP, encoding="latin-1"):
        m = LINE.match(line)
        if m:
            addr = int(m.group(2), 16)
            if addr:
                syms.append((addr, m.group(1), m.group(3)))
    syms.sort()
    return syms


def undecorate(name):
    if not name.startswith("?") or not os.path.exists(UNDNAME):
        return name
    r = subprocess.run([UNDNAME, name], capture_output=True, text=True, errors="replace")
    for line in r.stdout.splitlines():
        if line.startswith("is :- "):
            return line[6:].strip().strip('"')
    return name


def main():
    args = sys.argv[1:]
    if args[:1] == ["--log"]:
        text = open(args[1], encoding="utf-8", errors="replace").read()
        addrs = sorted(set(re.findall(r"\b(8[0-9A-Fa-f]{7})\b", text)))
    else:
        addrs = args
    syms = load()
    keys = [s[0] for s in syms]
    for a in addrs:
        v = int(a, 16)
        i = bisect.bisect_right(keys, v) - 1
        if i < 0 or v == 0:
            print(f"{a}: ?")
            continue
        addr, name, obj = syms[i]
        print(f"{a}: {undecorate(name)} +0x{v - addr:X}  [{obj}]")


if __name__ == "__main__":
    main()
