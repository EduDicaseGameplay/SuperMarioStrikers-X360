#!/usr/bin/env python3
"""Cruza os símbolos não resolvidos do link com os definidos nos objetos, pelo nome base.

  python -I Tools/symmatch.py [Builds/logs/link.log]

O MSVC põe na decoração o tipo das variáveis e a palavra class/struct dos tipos; o CodeWarrior não. Um símbolo
"não resolvido" cujo nome base existe definido com outra decoração é uma declaração que não bate com a definição.
Saída: para cada não resolvido, as definições candidatas (ou "nenhuma definição": falta código ou plataforma).
Usa o dumpbin do XDK (%XEDK%\\bin\\win32). Grava a tabela de símbolos em Builds/logs/defined_symbols.txt.
"""
import os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LOG = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "Builds", "logs", "link.log")
DUMPBIN = os.path.join(os.environ.get("XEDK", ""), "bin", "win32", "dumpbin.exe")
OUT = os.path.join(ROOT, "Builds", "logs", "defined_symbols.txt")

# dumpbin /symbols:  "008 00000000 SECT3  notype ()    External     | ?f@@YAXXZ (void __cdecl f(void))"
SYM = re.compile(r"^\w+ \w+ (SECT\w+|UNDEF)\s+\w+(?: \(\))?\s+External\s+\| (\S+)(?: \((.*)\))?$")


def defined_symbols():
    objs = []
    for base in ("game", "platform", "gx"):
        d = os.path.join(ROOT, "Builds", "obj", base)
        for dp, _, fs in os.walk(d):
            objs += [os.path.join(dp, f) for f in fs if f.endswith(".obj")]
    out = {}
    for i in range(0, len(objs), 40):
        r = subprocess.run([DUMPBIN, "/nologo", "/symbols"] + objs[i:i + 40], capture_output=True, text=True,
                           errors="replace")
        cur = None
        for line in r.stdout.splitlines():
            if line.startswith("Dump of file "):
                cur = os.path.relpath(line[13:].strip(), ROOT)
            m = SYM.match(line.strip())
            if m and m.group(1) != "UNDEF":
                out.setdefault(m.group(2), (m.group(3) or m.group(2), cur))
    return out


def base_name(undecorated):
    # "public: static class X __cdecl A::B::f(...)" -> "A::B::f";  "unsigned char g_x" -> "g_x"
    # ponteiro de função: "static struct glModel * (__cdecl* A::p)(struct glModel *)" -> "A::p"
    m = re.search(r"\(__cdecl\*\s*([\w:]+)\)", undecorated)
    if m:
        return m.group(1)
    s = re.sub(r"\(.*", "", undecorated).strip()
    s = re.sub(r"<[^<>]*>", "", re.sub(r"<[^<>]*>", "", s))
    return s.split()[-1] if s.split() else s


def main():
    defs = defined_symbols()
    with open(OUT, "w", encoding="utf-8") as f:
        for k, (und, obj) in sorted(defs.items()):
            f.write(f"{k}\t{und}\t{obj}\n")
    text = open(LOG, encoding="utf-8", errors="replace").read()
    unres = sorted(set(re.findall(r'unresolved external symbol "([^"]+)" \((\S+)\)', text)) |
                   set((m, m) for m in re.findall(r"unresolved external symbol (\w+) referenced", text)))
    by_base = {}
    for k, (und, obj) in defs.items():
        by_base.setdefault(base_name(und), []).append((k, und, obj))
    mismatch = missing = 0
    for und, mangled in unres:
        b = base_name(und)
        cands = [c for c in by_base.get(b, []) if c[0] != mangled]
        if cands:
            mismatch += 1
            print(f"DIFERENTE  {und}\n   definido: " + "\n   definido: ".join(f"{c[1]}  [{c[2]}]" for c in cands[:3]))
        else:
            missing += 1
            print(f"FALTA      {und}")
    print(f"\n{len(unres)} não resolvidos: {mismatch} com definição de outra decoração, {missing} sem definição")


if __name__ == "__main__":
    main()
