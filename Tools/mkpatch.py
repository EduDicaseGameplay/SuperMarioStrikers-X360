#!/usr/bin/env python3
"""Gera PortPatches/<nome>.patch com a mudança feita à mão em Builds/stage.

  python -I Tools/mkpatch.py NN-nome caminho/no/stage [outro/caminho ...]
  python -I Tools/mkpatch.py --regen        (refaz todos os patches a partir do stage atual)

A base de cada arquivo é a origem (decompilação ou MusyX) já com as reescritas mecânicas do stage.py, porque o
stage.py aplica as reescritas antes dos patches. Regra: um patch por arquivo; se outro patch já cobre o arquivo,
o script recusa (edite aquele, com o mesmo nome). Finais de linha preservados (a decompilação é CRLF).
"""
import difflib, os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import stage  # noqa: E402  (mesmas regras de reescrita e caminhos)

PATCHES = stage.PATCHES


def origin_of(rel):
    if rel.startswith("musyx/"):
        return os.path.join(stage.MUSYX, rel[len("musyx/"):])
    return os.path.join(stage.DECOMP, rel)


def rewritten_origin(rel):
    data = open(origin_of(rel), "rb").read().decode("latin-1")
    if rel.startswith(("include/", "src/")) and rel.endswith((".h", ".hpp", ".c", ".cpp", ".inc")):
        for _, rx, repl in stage.REWRITES:
            data = rx.sub(repl, data)
    return data


def files_of(patch_path):
    out = []
    for line in open(patch_path, "rb").read().decode("latin-1").splitlines():
        if line.startswith("+++ b/"):
            out.append(line[6:].strip())
    return out


def diff_text(rel):
    a = rewritten_origin(rel).splitlines(True)
    b = open(os.path.join(stage.STAGE, rel), "rb").read().decode("latin-1").splitlines(True)
    out = []
    for line in difflib.unified_diff(a, b, "a/" + rel, "b/" + rel, n=3):
        if line.startswith(("---", "+++")):
            line = line.rstrip("\r\n") + "\n"
        out.append(line)
        if not line.endswith("\n"):
            out.append("\n\\ No newline at end of file\n")
    return "".join(out)


def write_patch(name, rels):
    text = "".join(diff_text(r) for r in rels)
    path = os.path.join(PATCHES, name + ".patch")
    if not text:
        if os.path.exists(path):
            os.remove(path)
        print(f"{name}: sem diferença (patch removido)")
        return
    with open(path, "wb") as f:
        f.write(text.encode("latin-1"))
    adds = sum(1 for l in text.splitlines() if l.startswith("+") and not l.startswith("+++"))
    dels = sum(1 for l in text.splitlines() if l.startswith("-") and not l.startswith("---"))
    print(f"{name}: {len(rels)} arquivo(s), +{adds} -{dels}")


def main():
    os.makedirs(PATCHES, exist_ok=True)
    if sys.argv[1] == "--regen":
        for p in sorted(os.listdir(PATCHES)):
            if p.endswith(".patch"):
                write_patch(p[:-6], files_of(os.path.join(PATCHES, p)))
        return
    name, rels = sys.argv[1], [r.replace("\\", "/") for r in sys.argv[2:]]
    for p in sorted(os.listdir(PATCHES)):
        if p.endswith(".patch") and p[:-6] != name:
            clash = set(files_of(os.path.join(PATCHES, p))) & set(rels)
            if clash:
                sys.exit(f"{', '.join(sorted(clash))} já está em {p}: edite esse patch (mesmo nome)")
    write_patch(name, rels)


if __name__ == "__main__":
    main()
