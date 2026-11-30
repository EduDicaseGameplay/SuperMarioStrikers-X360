#!/usr/bin/env python3
"""Lê o último despejo [rastro] do log (build com Xbox360\\build_game.ps1 -Trace) e mostra onde a thread do jogo está.

  python -I Tools/trace_stack.py Tests/evidence/boot28/strikers.log

O despejo vem do mais novo para o mais velho. Endereço par = entrada de função (__penter); com o bit 0 ligado =
saída (__pexit). Andando do mais velho para o mais novo, cada saída fecha a entrada aberta mais recente da mesma
função; o que sobra aberto é a pilha de chamadas no fim do anel (a última é onde a thread parou de chamar funções).
"""
import bisect, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import addr2sym  # noqa: E402


def last_dump(path):
    lines = open(path, encoding="latin-1").read().splitlines()
    starts = [i for i, l in enumerate(lines) if l.startswith("[rastro]") and "entradas no total" in l]
    if not starts:
        sys.exit("nenhum despejo [rastro] no log (o XEX foi compilado com -Trace?)")
    vals = []
    for l in lines[starts[-1] + 1:]:
        if not l.startswith("[rastro]") or "entradas no total" in l:
            break
        vals += [int(v, 16) for v in re.findall(r"\b[0-9A-F]{8}\b", l)]
    return lines[starts[-1]], vals


def main():
    head, newest_first = last_dump(sys.argv[1])
    syms = addr2sym.load()
    keys = [s[0] for s in syms]

    def func(addr):
        i = bisect.bisect_right(keys, addr) - 1
        return syms[i] if i >= 0 else (0, "?", "?")

    names = {}

    def name(sym):
        if sym[1] not in names:
            names[sym[1]] = addr2sym.undecorate(sym[1])
        return names[sym[1]]

    print(head)
    stack, orphans = [], 0
    for v in reversed(newest_first):
        f = func(v & ~1)
        if v & 1:
            for j in range(len(stack) - 1, -1, -1):
                if stack[j][0] == f[0]:
                    del stack[j:]
                    break
            else:
                orphans += 1  # a entrada ficou antes do começo do anel
        else:
            stack.append((f[0], f, v))
    print(f"{len(newest_first)} eventos; {orphans} saidas sem entrada no anel (chamadores mais antigos)")
    print("abertas (da mais externa para a mais interna):")
    for _, f, v in stack:
        print(f"  {v:08X}  {name(f)}  [{f[2]}]")
    print("ultimos 12 eventos (mais novo primeiro):")
    for v in newest_first[:12]:
        f = func(v & ~1)
        print(f"  {'saida  ' if v & 1 else 'entrada'} {v & ~1:08X}  {name(f)}")


if __name__ == "__main__":
    main()
