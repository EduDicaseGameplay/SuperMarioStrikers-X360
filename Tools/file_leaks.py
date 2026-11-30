#!/usr/bin/env python3
"""Arquivos do jogo abertos e não fechados, a partir das linhas [file] do log (build de diagnóstico).

  python -I Tools/file_leaks.py Tests/evidence/<nome>/strikers.log

Linhas: "[file] abre <ptr> <nome> (de <chamador>|inteiro)" e "[file] fecha <ptr> (...)". O pool do jogo tem 32 arquivos
(DolphinFile); cheio, o DolphinFile::Open gira para sempre (STR-28). Mostra o máximo de abertos ao mesmo tempo, os que
ficaram abertos no fim e, para cada nome, quantas aberturas e fechamentos houve.
"""
import collections, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

# O nome pode ter espaços (streams de áudio): vai até o " (de XXXXXXXX)" ou " (inteiro)" do fim da linha.
OPEN = re.compile(r"^\[file\] abre ([0-9A-Fa-f]{8}) (.+?) \((?:de ([0-9A-Fa-f]{8})|inteiro)\)\s*$")
CLOSE = re.compile(r"^\[file\] fecha ([0-9A-Fa-f]{8})")


def main():
    path = sys.argv[1]
    live = {}
    peak = 0
    opens = collections.Counter()
    closes = collections.Counter()
    callers = {}
    for line in open(path, encoding="latin-1"):
        m = OPEN.match(line)
        if m:
            ptr, name, caller = m.group(1).upper(), m.group(2), m.group(3)
            if ptr == "00000000":
                print("FALHOU ao abrir (pool cheio?):", name)
                continue
            if ptr in live:
                print("aviso: %s aberto de novo sem fechar (%s -> %s)" % (ptr, live[ptr][0], name))
            live[ptr] = (name, caller)
            opens[name] += 1
            if caller:
                callers.setdefault(name, set()).add(caller)
            peak = max(peak, len(live))
            continue
        m = CLOSE.match(line)
        if m:
            ptr = m.group(1).upper()
            if ptr in live:
                closes[live[ptr][0]] += 1
                del live[ptr]
            else:
                print("aviso: fecha %s que nao estava aberto" % ptr)
    print("maximo de arquivos abertos ao mesmo tempo:", peak, "(pool: 32)")
    print("abertos no fim:", len(live))
    by_name = collections.Counter(v[0] for v in live.values())
    for name, n in by_name.most_common():
        print("  %3d  %s  (abriu %d, fechou %d, chamadores %s)" % (n, name, opens[name], closes[name],
                                                                    ",".join(sorted(callers.get(name, [])))))


if __name__ == "__main__":
    main()
