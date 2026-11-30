# SuperMarioStrikers-X360

**English** | [Português (Brasil)](#português-brasil)

A native Xbox 360 port of **Super Mario Strikers** (Nintendo GameCube), **in development**.

The game is rebuilt from its decompiled source code with the Xbox 360 SDK into a native `.xex` that runs
directly on the Xbox 360, with no GameCube emulation. Base version: the North American (USA) release.

**Status:** in development. On a real Xbox 360 it runs in **16:9 widescreen at 720p**, with audio and saves on its
own memory card: menus, team select and full matches, from kick-off to the highlights and the post-match screens.
Performance and many details are still being worked on.

**No game data is or will be included:** you need your own copy of the game.

## Screenshots (real Xbox 360 hardware)

| | |
|---|---|
| ![Main menu](screenshots/01-main-menu.jpg) | ![Team select](screenshots/02-team-select.jpg) |
| ![Today at the Palace](screenshots/03-today-at-the-palace.jpg) | ![Stadium in 16:9](screenshots/04-stadium-16x9.jpg) |
| ![Luigi's team](screenshots/05-luigi-team.jpg) | ![Mario's team takes the field](screenshots/06-mario-kickoff.jpg) |

## Building

You need Windows, the Xbox 360 SDK (with `XEDK` set), Python 3, Git for Windows and your own disc image (USA).

1. Clone [smstrikers-decomp](https://github.com/yannicksuter/smstrikers-decomp) at commit `d1f357f` into
   `Reference/smstrikers-decomp`, and [strikers](https://github.com/new-coke/strikers) at commit `8deaf47` into
   `Reference/strikers-pc`.
2. `python -I Tools/gc_iso.py extract <your disc image> GameData/G4QE01`
3. `python -I Tools/stage.py`
4. In PowerShell:
   ```
   Xbox360\build_gx.ps1
   Xbox360\build_game.ps1
   Xbox360\build_platform.ps1
   Xbox360\build_xex.ps1 -Unresolved
   python -I Tools/symmatch.py
   python -I Tools/link_fixups.py
   Xbox360\build_platform.ps1
   Xbox360\build_xex.ps1
   ```
5. Copy `Builds/xex/default.xex` and the `sys` and `files` folders from `GameData/G4QE01` to one folder on the
   console.

---

## Português (Brasil)

Port nativo de **Super Mario Strikers** (Nintendo GameCube) para Xbox 360, **em desenvolvimento**.

O jogo é recompilado a partir do seu código-fonte decompilado com o SDK do Xbox 360, gerando um `.xex` nativo
que roda direto no Xbox 360, sem emulação de GameCube. Versão-base: a norte-americana (USA).

**Estado:** em desenvolvimento. Num Xbox 360 de verdade roda em **16:9 widescreen a 720p**, com áudio e saves no
próprio cartão de memória: menus, seleção de times e partidas completas, do pontapé inicial aos melhores momentos e
às telas do fim de jogo. Desempenho e muitos detalhes ainda estão em andamento.

**Nenhum dado do jogo é ou será incluído:** é preciso ter a sua própria cópia do jogo.

### Compilando

É preciso ter Windows, o SDK do Xbox 360 (com `XEDK` definido), Python 3, Git for Windows e a imagem do seu próprio
disco (USA).

1. Clone o [smstrikers-decomp](https://github.com/yannicksuter/smstrikers-decomp) no commit `d1f357f` em
   `Reference/smstrikers-decomp`, e o [strikers](https://github.com/new-coke/strikers) no commit `8deaf47` em
   `Reference/strikers-pc`.
2. `python -I Tools/gc_iso.py extract <imagem do seu disco> GameData/G4QE01`
3. `python -I Tools/stage.py`
4. No PowerShell, os mesmos comandos do passo 4 acima.
5. Copie `Builds/xex/default.xex` e as pastas `sys` e `files` de `GameData/G4QE01` para uma pasta no console.

Super Mario Strikers is a trademark of Nintendo. This project is not affiliated with or endorsed by Nintendo.
