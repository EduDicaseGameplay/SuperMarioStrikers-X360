#!/usr/bin/env python3
"""Separa declaração e inicialização em linhas do stage: `T* nome = expr;` -> `T* nome; nome = expr;`.

  python -I Tools/split_decl.py <arquivo relativo ao stage> <linha> [<linha> ...]

Para os saltos de `case`/`default` sobre uma inicialização (C2360/C2361), que o CodeWarrior aceita e o C++ padrão
não. Só serve para variável escalar ou ponteiro (sem construtor): pular a declaração sem inicializador é válido e o
valor é o mesmo, pois a atribuição fica no mesmo lugar. Depois: sh Tools/mkpatch.sh NN-nome <arquivo>.
"""
import os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DECL = re.compile(r"^(\s*)((?:const\s+)?[A-Za-z_][\w:<>]*(?:\s*\*+\s*|\s+))([A-Za-z_]\w*)\s*=\s*(.+;)(\s*(?://.*)?)$")


def main():
    rel, lines = sys.argv[1], [int(x) for x in sys.argv[2:]]
    path = os.path.join(ROOT, "Builds", "stage", rel)
    data = open(path, "rb").read().decode("latin-1")
    nl = "\r\n" if "\r\n" in data else "\n"
    rows = data.split(nl)
    for ln in lines:
        row = rows[ln - 1]
        m = DECL.match(row)
        if not m:
            sys.exit(f"{rel}:{ln}: não é uma declaração simples com inicializador: {row.strip()}")
        ind, typ, name, expr, tail = m.groups()
        rows[ln - 1] = f"{ind}{typ.rstrip()} {name}; {name} = {expr}{tail}".replace("* ", "*", 0)
        print(f"{rel}:{ln}: {rows[ln - 1].strip()}")
    open(path, "wb").write(nl.join(rows).encode("latin-1"))


if __name__ == "__main__":
    main()
