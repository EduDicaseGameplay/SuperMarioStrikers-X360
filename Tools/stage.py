#!/usr/bin/env python3
"""Monta Builds/stage: a árvore que o cl do XDK compila.

  python -I Tools/stage.py [--version G4QE01]

1. Copia da decompilação (Reference/smstrikers-decomp, só leitura) os cabeçalhos e as fontes que este port compila:
   include/, src/Game, src/NL, src/ode, src/Dolphin/mtx; e o MusyX (MIT) de Reference/strikers-pc/.../extern/musyx.
2. Aplica as reescritas mecânicas (REWRITES) e depois, em ordem, os patches de PortPatches/*.patch
   (diff unificado, -p1, um patch por arquivo, feitos com Tools/mkpatch.py sobre o texto já reescrito).
3. Grava Builds/stage/sources.txt: as unidades de Game/NL/ode que o configure.py da decompilação liga na versão,
   mais o MusyX de runtime.

O stage contém código reconstruído do jogo: fica em Builds/ (no .gitignore) e nunca é publicado.
Não executa nada da decompilação: o configure.py só é lido como texto.
"""
import os, re, shutil, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DECOMP = os.path.join(ROOT, "Reference", "smstrikers-decomp")
MUSYX = os.path.join(ROOT, "Reference", "strikers-pc", "smstrikers-port", "extern", "musyx")
PCPORT = os.path.join(ROOT, "Reference", "strikers-pc", "smstrikers-port")
MTX_FILES = ("mtx.c", "mtx44.c", "quat.c", "vec.c", "mtxvec.c")
# Partes do SDK compiladas como estão na decompilação (C puro): caminhos relativos a src/Dolphin.
SDK_FILES = ("os/OSAlloc.c", "os/OSArena.c", "pad/Padclamp.c", "thp/THPAudio.c")
STAGE = os.path.join(ROOT, "Builds", "stage")
PATCHES = os.path.join(ROOT, "PortPatches")

GAME_LIBS = ("Game/", "NL/", "ode/")
# MusyX de runtime que o jogo usa (a mesma lista que o port de PC compila, menos hw_pc.c, que é dele).
MUSYX_RUNTIME = """CheapReverb/creverb.c CheapReverb/creverb_fx.c Chorus/chorus_fx.c Delay/delay_fx.c
StdReverb/reverb.c StdReverb/reverb_fx.c dsp_import.c hardware.c hw_aramdma.c hw_dspctrl.c hw_lib_dolphin.c
hw_memory.c hw_volconv.c s_data.c seq.c seq_api.c snd3d.c snd_init.c snd_math.c snd_midictrl.c snd_service.c
snd_synthapi.c stream.c synth.c synth_ac.c synth_adsr.c synth_dbtab.c synth_vsamples.c synthdata.c
synthmacros.c synthvoice.c hw_pc.c""".split()  # hw_pc.c: alvo "PC" do MusyX sobre o mixer de software


def game_units(version):
    """Unidades do configure.py ligadas na versão: Object(MatchingFor(...), "lib/arquivo", ...)."""
    text = open(os.path.join(DECOMP, "configure.py"), encoding="utf-8").read()
    units = []
    for m in re.finditer(r'Object\(\s*MatchingFor\(([^)]*)\)\s*,\s*"([^"]+)"', text):
        versions, path = m.group(1), m.group(2)
        if version in versions and path.startswith(GAME_LIBS):
            units.append("src/" + path)
    return units


# Reescritas mecânicas, aplicadas a todo o stage depois dos patches. Só entram as que são exatas no Xenon e
# repetidas demais para patch um a um (o mesmo papel do xenon/tools/xrewrite.py do Sunshine 360).
REWRITES = [
    # O cl exige size_t como 1º parâmetro de operator new; no Xenon size_t e unsigned long têm 32 bits.
    ("operator-new-size_t", re.compile(r"\boperator new(\s*\[\s*\])?\s*\(\s*unsigned long\b"),
     lambda m: "operator new" + (m.group(1) or "") + "(size_t"),
    # `asm { b rotulo }`: desvio que a decompilação escreve em assembly só para casar o código; é um goto.
    ("asm-branch-goto", re.compile(r"\basm\s*\{\s*b\s+(\w+)\s*\}"), lambda m: "goto " + m.group(1) + ";"),
    # union anônima de um membro só (truque para o CW não chamar o construtor): o cl do VS2010 recusa membro com
    # construtor em union. Vira declaração comum; o construtor padrão roda antes de o código atribuir o valor.
    ("single-member-union", re.compile(r"\bunion\s*\{\s*([A-Za-z_][\w:<>, ]*?)\s+(\w+)\s*;\s*\}\s*;"),
     lambda m: m.group(1) + " " + m.group(2) + ";"),
    # `#pragma push`/`#pragma pop` do CW salvam e restauram todos os pragmas; o cl só entende o `#pragma pack(1)`
    # que vem entre eles e o deixava ligado para o resto da unidade (C4103: structs empacotadas por engano).
    # pack(push)/pack(pop) restaura o alinhamento como o CW fazia; nos .cpp elas cercam pragmas sem efeito no cl.
    ("pragma-push-pop", re.compile(r"(?m)^([ \t]*)#pragma[ \t]+(push|pop)[ \t]*(?=\r?$)"),
     lambda m: m.group(1) + "#pragma pack(" + m.group(2) + ")"),
    # `T x AT_ADDRESS(endereço);` do CW declara um objeto num endereço fixo (registradores de hardware, campos da
    # memória baixa do GameCube). No cl a macro é vazia e a linha virava uma definição em cada unidade (LNK2005).
    # No Xenon vira declaração `extern`; o que o jogo usar dela a plataforma define uma vez (Source/xenon/platform).
    ("at-address-extern", re.compile(r"(?m)^([ \t]*)(?!#)([^\r\n;]*?\S)[ \t]+AT_ADDRESS\(([^\r\n]*)\);"),
     lambda m: m.group(1) + "extern " + m.group(2) + "; /* PORT(xenon): was AT_ADDRESS(" + m.group(3) + ") */"),
    # `new (nlMalloc(N * sizeof(T) + 0x10, ...)) T[n]`, liberado depois em `ptr - 0x10`: o cabeçalho de 16 bytes do new[]
    # do CW. Vira xe_cw_new_array<T> (xe_prelude.h), que grava o mesmo cabeçalho (boot17: heap perdido no ~Config).
    ("cw-placement-new-array",
     re.compile(r"new\s*\((nlMalloc\((?:[^()]|\([^()]*\))*\+\s*0x10(?:[^()]|\([^()]*\))*\))\)\s*([A-Za-z_]\w*)\[([^\]]+)\]"),
     lambda m: "xe_cw_new_array<" + m.group(2) + ">(" + m.group(1) + ", " + m.group(3) + ")"),
    # Objeto `const` zerado que o jogo escreve por cast (`(T&)g_Settings`, CrowdMood.cpp): o CW o punha em memória
    # gravável; o cl põe `const` em .rdata e a primeira escrita é uma exceção de acesso (boot15 no Xenia: a thread do
    # jogo morreu em CrowdMood::ReadConfig). Sem `const` o comportamento é o mesmo e a escrita vale.
    ("const-zero-object", re.compile(r"(?m)^([ \t]*(?:static[ \t]+)?)const[ \t]+([A-Za-z_]\w*[ \t]+[A-Za-z_]\w*(?:\[[^\]\r\n]*\])?[ \t]*=[ \t]*\{[ \t]*0?[ \t]*\};)"),
     lambda m: m.group(1) + m.group(2) + " /* PORT(xenon): written at run time; was const */"),
    # Seções do linker do CW (`.sdata2`, `.ctors`...): sem efeito no programa, o cl do XDK não tem essa sintaxe.
    ("declspec-section", re.compile(r'__declspec\(\s*section\s+"[^"]*"\s*\)\s*'), lambda m: ""),
    # Compound literal C99 em C++ (o VS2010 não tem): só para os agregados do jogo em que aparece.
    ("compound-literal", re.compile(r"\(\s*(nlColour|nlVector3|nlVector4|nlVector2)\s*\)\s*\{([^{}]*)\}"),
     lambda m: "xe_cl<" + m.group(1) + ">(" + m.group(2).strip() + ")"),
    # `((unsigned long&)p)++` sobre uma variável ponteiro (índice guardado num ponteiro, para casar o binário): o cl
    # do XDK perde o incremento e o laço roda uma vez só. No GCStream.h isso devolvia só o primeiro buffer de cada
    # stream estéreo; os buffers vazavam e o console caía na partida (STR-24, boot49). xe_punned_inc faz o mesmo
    # incremento por atribuição (xe_prelude.h).
    ("punned-increment", re.compile(r"\(\(unsigned long&\)(\w+)\)\+\+"), lambda m: "xe_punned_inc(" + m.group(1) + ")"),
]


def rewrite_tree():
    counts = {name: 0 for name, _, _ in REWRITES}
    for base in ("include", "src"):
        for dirpath, _, files in os.walk(os.path.join(STAGE, base)):
            for fn in files:
                if not fn.endswith((".h", ".hpp", ".c", ".cpp", ".inc")):
                    continue
                p = os.path.join(dirpath, fn)
                with open(p, "rb") as f:
                    data = f.read().decode("latin-1")
                new = data
                for name, rx, repl in REWRITES:
                    new, n = rx.subn(repl, new)
                    counts[name] += n
                if new != data:
                    with open(p, "wb") as f:
                        f.write(new.encode("latin-1"))
    return counts


# Tabelas de modo de vídeo do SDK que o jogo usa: só as definições de dados, tiradas do GXFrameBuf.c da
# decompilação (o arquivo inteiro também define funções GX que o núcleo GX do Sunshine já tem).
RENDER_MODES = ("GXNtsc480IntDf", "GXNtsc480Prog", "GXMpal480IntDf", "GXEurgb60Hz480IntDf")


def extract_render_modes():
    src = open(os.path.join(DECOMP, "src", "Dolphin", "gx", "GXFrameBuf.c"), "rb").read().decode("latin-1")
    out = ["/* GERADO por Tools/stage.py a partir de src/Dolphin/gx/GXFrameBuf.c da decompilacao. Nao versionar. */",
           "#include <dolphin/gx.h>", '#ifdef __cplusplus', 'extern "C" {', '#endif']
    for name in RENDER_MODES:
        m = re.search(r"GXRenderModeObj\s+" + name + r"\s*=\s*\{.*?\};", src, re.S)
        if not m:
            sys.exit(f"modo de video {name} nao encontrado no GXFrameBuf.c")
        out.append(m.group(0))
    out += ['#ifdef __cplusplus', '}', '#endif', '']
    rel = "src/xenon_gen/gx_rendermodes.c"
    os.makedirs(os.path.join(STAGE, "src", "xenon_gen"), exist_ok=True)
    with open(os.path.join(STAGE, *rel.split("/")), "w", newline="\r\n") as f:
        f.write("\n".join(out))
    return rel


def patch_exe():
    """GNU patch: no PATH ou o do Git for Windows."""
    found = shutil.which("patch")
    if found:
        return found
    for base in (os.environ.get("ProgramFiles", r"C:\Program Files"), os.environ.get("ProgramFiles(x86)", "")):
        cand = os.path.join(base, "Git", "usr", "bin", "patch.exe")
        if base and os.path.exists(cand):
            return cand
    sys.exit("GNU patch nao encontrado (instale o Git for Windows)")


def copytree(src, dst):
    shutil.copytree(src, dst, dirs_exist_ok=True)


def main():
    version = sys.argv[sys.argv.index("--version") + 1] if "--version" in sys.argv else "G4QE01"
    # Esvazia o conteúdo em vez de apagar a pasta: no Windows uma pasta aberta como diretório de trabalho de
    # outro processo não pode ser removida.
    os.makedirs(STAGE, exist_ok=True)
    for entry in os.listdir(STAGE):
        p = os.path.join(STAGE, entry)
        if os.path.isdir(p):
            shutil.rmtree(p)
        else:
            os.remove(p)
    copytree(os.path.join(DECOMP, "include"), os.path.join(STAGE, "include"))
    for sub in ("Game", "NL", "ode", os.path.join("Dolphin", "mtx")):
        copytree(os.path.join(DECOMP, "src", sub), os.path.join(STAGE, "src", sub))
    # MTX/QUAT/VEC do SDK: as versões do port de PC, em que cada função PS* (paired singles, assembly do Gekko) chama
    # a gêmea C_ do mesmo arquivo (mudança CC0 do port de PC; a matemática é a do SDK e não depende da ordem dos bytes).
    for fn in MTX_FILES:
        shutil.copyfile(os.path.join(PCPORT, "src", "Dolphin", "mtx", fn), os.path.join(STAGE, "src", "Dolphin", "mtx", fn))
    # Arena e heap do SDK, como estão na decompilação (C puro sobre a memória da arena).
    for rel in SDK_FILES:
        dst = os.path.join(STAGE, "src", "Dolphin", *rel.split("/"))
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(os.path.join(DECOMP, "src", "Dolphin", *rel.split("/")), dst)
    copytree(os.path.join(MUSYX, "include"), os.path.join(STAGE, "musyx", "include"))
    copytree(os.path.join(MUSYX, "src"), os.path.join(STAGE, "musyx", "src"))


    # Reescritas mecânicas primeiro; os patches (Tools/mkpatch.py) são feitos sobre o texto já reescrito.
    rewritten = rewrite_tree()

    patches = sorted(p for p in os.listdir(PATCHES) if p.endswith(".patch")) if os.path.isdir(PATCHES) else []
    for p in patches:
        r = subprocess.run([patch_exe(), "-p1", "--binary", "--forward", "--batch", "-s", "-d", STAGE, "-i", os.path.join(PATCHES, p)],
                           capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit(f"patch {p} falhou:\n{r.stdout}{r.stderr}")
    # O cabeçalho que o configure.py gera por cópia (generate_nlfunction_headers.py só copia o modelo). Copiado depois
    # dos patches, para levar as correções do modelo (48-xenon-function-copy).
    shutil.copyfile(os.path.join(STAGE, "include", "NL", "detail", "nlFunctionPreProcTemplate.h"),
                    os.path.join(STAGE, "include", "NL", "detail", "nlFunction1PreProcTemplate.h"))

    units = game_units(version)
    # ODE que o configure.py não lista mas o jogo chama (dDot, dSolveL1, dRand, dInternalStepIsland): o executável
    # original os trouxe de uma biblioteca pronta. Mesma lista que o port de PC registrou.
    units += ["src/ode/" + u for u in ("fastdot.c", "fastlsolve.c", "fastltsolve.c", "fastldlt.c", "misc.cpp", "step.cpp")]
    units += ["src/Dolphin/mtx/" + fn for fn in MTX_FILES]
    units += ["src/Dolphin/" + rel for rel in SDK_FILES]
    units.append(extract_render_modes())
    units += ["musyx/src/musyx/runtime/" + u for u in MUSYX_RUNTIME]
    missing = [u for u in units if not os.path.exists(os.path.join(STAGE, u))]
    with open(os.path.join(STAGE, "sources.txt"), "w") as f:
        f.write("\n".join(u for u in units if u not in missing) + "\n")
    print(f"stage {version}: {len(units) - len(missing)} unidades, {len(patches)} patches, "
          f"{sum(rewritten.values())} reescritas mecânicas, {len(missing)} ausentes")
    for k, v in rewritten.items():
        print(f"  reescrita {k}: {v}")
    for u in missing:
        print("  ausente:", u)


if __name__ == "__main__":
    main()
