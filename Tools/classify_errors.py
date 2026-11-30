#!/usr/bin/env python3
"""Resume o log do cl: erros por código/mensagem e por arquivo.
  python -I Tools/classify_errors.py [Builds/logs/build_game.log] [N]
"""
import collections, re, sys

path = sys.argv[1] if len(sys.argv) > 1 else "Builds/logs/build_game.log"
n = int(sys.argv[2]) if len(sys.argv) > 2 else 30
text = open(path, encoding="latin-1").read()
errs = re.findall(r"^\s*(.*?)\((\d+)\) ?: (?:fatal )?error (C\d+): (.*)$", text, re.M)
print(len(errs), "erros com local")
by = collections.Counter((c, re.sub(r"'[^']*'", "'X'", m.strip())[:100]) for f, l, c, m in errs)
for (code, msg), v in by.most_common(n):
    print(f"{v:5d} {code} {msg}")
files = collections.Counter(re.sub(r"^.*[\\/]stage[\\/]", "", f) for f, l, c, m in errs)
print("\narquivos com mais erros (cabeçalhos incluídos):")
for k, v in files.most_common(n):
    print(f"{v:5d} {k}")
first = {}
for f, l, c, m in errs:
    first.setdefault((c, re.sub(r"'[^']*'", "'X'", m.strip())[:100]), f"{re.sub(r'^.*[/\\\\]stage[/\\\\]', '', f)}({l}): {m.strip()[:140]}")
print("\nprimeiro exemplo de cada tipo:")
for k, _ in by.most_common(n):
    print("  ", first[k])
