#!/usr/bin/env python3
"""Põe `#ifndef TARGET_XENON` em volta de declarações que só existem para casar o binário no CodeWarrior.

  python -I Tools/guard_decl.py <arquivo relativo ao stage> <linha> [<linha> ...]

Casos (cl do VS2010):
- C2908: `template <>` + declaração de especialização explícita sem corpo, depois que o template já foi instanciado.
  Só é seguro tirar quando a especialização não tem definição em lugar nenhum (o CW usava a instância implícita).
  O script procura no stage inteiro `Nome<args>(` seguido de `{`; se achar, recusa.
- C3416: `template void X::f<T>(T&);` (instanciação explícita de algo já especializado): redundante.
Depois: sh Tools/mkpatch.sh NN-nome <arquivo>.
"""
import os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STAGE = os.path.join(ROOT, "Builds", "stage")


def is_definition_at(rows, i, sig):
    """Linha i tem `sig` como definição: nada de '(' , '=' ou palavra de controle antes da assinatura (uma chamada
    dentro de `if (...) {` ou de uma atribuição não conta) e, depois dela, um '{' antes de qualquer ';'."""
    row = rows[i]
    k = row.find(sig)
    before = row[:k]
    if "(" in before or "=" in before or re.search(r"\b(if|while|return|for|switch)\b", before):
        return False
    rest = row[k + len(sig):] + " " + " ".join(rows[i + 1:i + 4])
    semi, brace = rest.find(";"), rest.find("{")
    return brace != -1 and (semi == -1 or brace < semi)


def has_definition(sig):
    for base in ("src", "include"):
        for dp, _, fs in os.walk(os.path.join(STAGE, base)):
            for fn in fs:
                if fn.endswith((".cpp", ".h", ".hpp", ".inc")):
                    t = open(os.path.join(dp, fn), "rb").read().decode("latin-1")
                    if sig not in t:
                        continue
                    rows = t.splitlines()
                    for i, row in enumerate(rows):
                        if sig in row and is_definition_at(rows, i, sig):
                            return f"{os.path.join(dp, fn)}:{i + 1}"
    return None


def main():
    rel, lines = sys.argv[1], sorted({int(x) for x in sys.argv[2:]}, reverse=True)
    path = os.path.join(STAGE, rel)
    data = open(path, "rb").read().decode("latin-1")
    nl = "\r\n" if "\r\n" in data else "\n"
    rows = data.split(nl)
    for ln in lines:
        i = ln - 1
        row = rows[i].strip()
        start = i
        if not row.startswith("template void") and i > 0 and rows[i - 1].strip() == "template <>":
            start = i - 1
            m = re.search(r"([A-Za-z_]\w*<[^()]*>)\s*\(", row)
            if not m:
                sys.exit(f"{rel}:{ln}: não reconheço a especialização: {row}")
            where = has_definition(m.group(1) + "(")
            if where:
                sys.exit(f"{rel}:{ln}: {m.group(1)} tem definição em {where}; não é seguro tirar")
        elif not row.startswith("template "):
            sys.exit(f"{rel}:{ln}: não é declaração de template: {row}")
        if not row.endswith(";"):
            sys.exit(f"{rel}:{ln}: declaração em várias linhas, faça à mão: {row}")
        rows[start:i + 1] = ["#ifndef TARGET_XENON // PORT(xenon): only there to match the CW binary"] + rows[start:i + 1] + ["#endif"]
        print(f"{rel}:{ln}: protegido: {row[:100]}")
    open(path, "wb").write(nl.join(rows).encode("latin-1"))


if __name__ == "__main__":
    main()
