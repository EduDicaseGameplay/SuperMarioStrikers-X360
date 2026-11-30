#!/usr/bin/env python3
"""Gera as ligações de link que o CodeWarrior fazia sozinho, a partir de Xbox360/link_fixups.txt (revisado à mão).

  python -I Tools/link_fixups.py         (depois de um link com Xbox360\\build_xex.ps1 -Unresolved e Tools/symmatch.py)

Entradas do arquivo (uma por linha, '#' comenta; o nome é o "undecorated" exato do link.log):
  alias <nome>   o nome pedido vira o símbolo definido de mesmo nome base (o MSVC decora o tipo das variáveis e
                 class/struct; o CW não, e o código casado depende disso). Exige um candidato só, do mesmo tipo
                 (dado com dado, função com função).
  stub <nome>    código morto do original (o linker do CW descartava quem o referencia): função que grava o nome no
                 log e para o jogo. Nunca para um nome do SDK (OS, GX, DVD...): esses são plataforma.
Saída: Builds/xex/fixups.rsp (/ALTERNATENAME para o link) e Builds/gen/xe_link_stubs.cpp.
"""
import os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LIST = os.path.join(ROOT, "Xbox360", "link_fixups.txt")
LOG = os.path.join(ROOT, "Builds", "logs", "link.log")
DEFS = os.path.join(ROOT, "Builds", "logs", "defined_symbols.txt")
RSP = os.path.join(ROOT, "Builds", "xex", "fixups.rsp")
STUBS = os.path.join(ROOT, "Builds", "gen", "xe_link_stubs.cpp")
SDK = re.compile(r"^(GX|OS|DVD|VI|PAD|CARD|AR|AI|DSP|SI|EXI|DC|IC|LC|PPC|THP|VM|PS|C_)[A-Z]")

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from symmatch import base_name  # noqa: E402


def is_function(undecorated):
    return "(" in undecorated and "__cdecl" in undecorated and "(__cdecl*" not in undecorated


def main():
    text = open(LOG, encoding="utf-8", errors="replace").read()
    unres = {}
    for und, mangled in re.findall(r'unresolved external symbol "([^"]+)" \((\S+)\)', text):
        unres[und.strip()] = mangled
    for name in re.findall(r"unresolved external symbol (\w+) referenced", text):
        unres.setdefault(name, name)
    by_base = {}
    for line in open(DEFS, encoding="utf-8"):
        mangled, und, obj = line.rstrip("\n").split("\t")
        by_base.setdefault(base_name(und), []).append((mangled, und, obj))

    # O link.log vem de `build_xex.ps1 -Unresolved`, que linka sem fixups.rsp: a lista de não resolvidos é completa.
    rsp, stubs, errors, n_alias = [], [], [], 0
    for raw in open(LIST, encoding="utf-8"):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        kind, name = line.split(None, 1)
        mangled = unres.get(name)
        if kind == "alias":
            if mangled is None:
                errors.append(f"alias sem não resolvido correspondente no link.log: {name}")
                continue
            cands = [c for c in by_base.get(base_name(name), []) if c[0] != mangled and is_function(c[1]) == is_function(name)]
            if len(cands) != 1:
                errors.append(f"alias com {len(cands)} candidatos para {name}: " + "; ".join(c[1] for c in cands[:4]))
                continue
            rsp.append(f"/ALTERNATENAME:{mangled}={cands[0][0]}")
            n_alias += 1
        elif kind == "stub":
            if mangled is None:
                errors.append(f"stub sem não resolvido correspondente no link.log: {name}")
                continue
            if SDK.match(base_name(name).split("::")[0]) or not is_function(name):
                errors.append(f"stub recusado (SDK ou dado): {name}")
                continue
            i = len(stubs)
            stubs.append((i, name))
            rsp.append(f"/ALTERNATENAME:{mangled}=xe_link_stub_{i}")
        else:
            errors.append(f"tipo desconhecido: {kind}")
    if errors:
        sys.exit("\n".join(errors))
    os.makedirs(os.path.dirname(RSP), exist_ok=True)
    os.makedirs(os.path.dirname(STUBS), exist_ok=True)
    with open(RSP, "w", encoding="ascii") as f:
        f.write("\n".join(rsp) + "\n")
    with open(STUBS, "w", encoding="utf-8") as f:
        f.write("// GERADO por Tools/link_fixups.py a partir de Xbox360/link_fixups.txt. Não editar.\n")
        f.write("// Código morto do jogo original: se for chamado, o nome vai para o log e o jogo para.\n")
        f.write('extern "C" void xe_link_stub_hit(const char* name);\n')
        for i, name in stubs:
            esc = name.replace("\\", "\\\\").replace('"', '\\"')
            f.write(f'extern "C" void xe_link_stub_{i}(void) {{ xe_link_stub_hit("{esc}"); }}\n')
    print(f"{n_alias} aliases, {len(stubs)} stubs -> {os.path.relpath(RSP, ROOT)}, {os.path.relpath(STUBS, ROOT)}")


if __name__ == "__main__":
    main()
