#!/usr/bin/env python3
"""Compara as linhas [lock] de dois strikers.log (host e cliente do online) quadro a quadro.

  python -I Tools/compare_lock.py strikers_host.log strikers_cliente.log

Cada console escreve a cada 30 quadros: "[lock] quadro N hash H semente S bola X Y". No online, os dois jogam a mesma
partida, então as linhas do mesmo quadro têm de ser iguais. Mostra quantos quadros batem e o primeiro que diverge.
"""
import re, sys

LOCK = re.compile(r"\[lock\] quadro (\d+) (.*)$")


def read(path):
    out = {}
    with open(path, "rb") as f:
        for raw in f:
            m = LOCK.search(raw.decode("latin-1").rstrip())
            if m:
                out[int(m.group(1))] = m.group(2)
    return out


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    a, b = read(sys.argv[1]), read(sys.argv[2])
    common = sorted(set(a) & set(b))
    print("%s: %d linhas [lock]; %s: %d linhas; em comum: %d" % (sys.argv[1], len(a), sys.argv[2], len(b), len(common)))
    if not common:
        print("nada para comparar (os dois logs precisam ser do online, com linhas [lock])")
        return 1
    for n in common:
        if a[n] != b[n]:
            ok = [f for f in common if f < n]
            print("DIVERGIU no quadro %d (iguais ate o quadro %s)" % (n, ok[-1] if ok else "nenhum"))
            print("  1: %s" % a[n])
            print("  2: %s" % b[n])
            return 1
    print("IGUAIS: %d quadros conferidos, do %d ao %d (%.1f min de jogo a 30 por segundo)" %
          (len(common), common[0], common[-1], common[-1] / 30.0 / 60.0))
    return 0


if __name__ == "__main__":
    sys.exit(main())
