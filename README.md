# SuperMarioStrikers-X360

**English** | [Português (Brasil)](#português-brasil)

I'm porting **Super Mario Strikers** (Nintendo GameCube) natively to the Xbox 360. It is **in development**.

I rebuild the game from its decompiled source code with the Xbox 360 SDK into a native `.xex` that runs directly on
the Xbox 360, with no GameCube emulation. I use the North American (USA) release as the base.

**Where it stands:** on my Xbox 360 it runs in **16:9 widescreen at 720p**, with audio and saves on its own memory
card. Menus, team select, full matches and complete Cup tournaments work, from kick-off to the highlights and the
standings. I'm still working on performance and many details.

**Online (experimental):** two players, one on each console, at home or over the internet. I played full matches
over the internet against a friend, with both consoles staying identical frame by frame. See [Online](#online-2-players).

**I don't include any game data, and I never will:** you need your own copy of the game.

## Screenshots (my Xbox 360)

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

## Online (2 players)

Both consoles run the same `default.xex` (built from the same code) with the same USA game files. Put a
`strikers_online.txt` next to the `default.xex`: the host uses the one in `Online/console_HOST`, the other player the
one in `Online/console_CLIENTE`. Without that file the game is the normal one, with saves.

- On the same network the client finds the host by itself. Start the host first.
- Over the internet the host forwards UDP port 47340 to their console, and the client puts the host's public IP on
  the `host=` line.
- Online there is no memory card, so both start from the same state.
- If a player leaves, the other one goes on after about 10 seconds. Holding B for a second on the waiting screen
  drops online and starts the normal game.

The full guide (in Portuguese) is in `Online/LEIA-ME_ONLINE.txt`, and a short one on playing offline and on who can
host (public IP) in `Online/COMO_JOGAR_ONLINE_E_OFFLINE.txt`. `Online/pc` lets a PC take the place of one of the
consoles for testing (Python 3, keyboard or an Xbox controller).

---

## Português (Brasil)

Estou portando **Super Mario Strikers** (Nintendo GameCube) de forma nativa para o Xbox 360. O projeto está **em
desenvolvimento**.

Recompilo o jogo a partir do código-fonte decompilado com o SDK do Xbox 360, gerando um `.xex` nativo que roda direto
no Xbox 360, sem emulação de GameCube. Uso como base a versão norte-americana (USA).

**Como está:** no meu Xbox 360 roda em **16:9 widescreen a 720p**, com áudio e saves no próprio cartão de memória.
Menus, seleção de times, partidas completas e Copas inteiras funcionam, do pontapé inicial aos melhores momentos e à
classificação. Ainda estou trabalhando no desempenho e em muitos detalhes.

**Online (experimental):** dois jogadores, um em cada console, em casa ou pela internet. Joguei partidas inteiras
pela internet contra um amigo, com os dois consoles iguais quadro a quadro. Veja [Online](#online-2-jogadores).

**Não incluo nenhum dado do jogo, e nunca vou incluir:** é preciso ter a sua própria cópia do jogo.

### Compilando

Você precisa de Windows, do SDK do Xbox 360 (com `XEDK` definido), de Python 3, do Git for Windows e da imagem do seu
próprio disco (USA).

1. Clone o [smstrikers-decomp](https://github.com/yannicksuter/smstrikers-decomp) no commit `d1f357f` em
   `Reference/smstrikers-decomp`, e o [strikers](https://github.com/new-coke/strikers) no commit `8deaf47` em
   `Reference/strikers-pc`.
2. `python -I Tools/gc_iso.py extract <imagem do seu disco> GameData/G4QE01`
3. `python -I Tools/stage.py`
4. No PowerShell, os mesmos comandos do passo 4 acima.
5. Copie `Builds/xex/default.xex` e as pastas `sys` e `files` de `GameData/G4QE01` para uma pasta no console.

### Online (2 jogadores)

Os dois consoles usam a mesma `default.xex` (compilada do mesmo código) e os mesmos arquivos do jogo (USA). Coloque um
`strikers_online.txt` junto da `default.xex`: o host usa o de `Online/console_HOST`, o outro jogador o de
`Online/console_CLIENTE`. Sem esse arquivo o jogo é o normal, com save.

- Na mesma rede o cliente acha o host sozinho. Abra o host primeiro.
- Pela internet o host abre a porta UDP 47340 para o console dele, e o cliente põe o IP público do host na linha
  `host=`.
- No online não tem cartão de memória, para os dois começarem iguais.
- Se um jogador sair, o outro continua depois de uns 10 segundos. Segurar B por um segundo na tela de espera desliga
  o online e começa o jogo normal.

O guia completo está em `Online/LEIA-ME_ONLINE.txt`, e um curto sobre jogar offline e quem pode ser host (IP público) em
`Online/COMO_JOGAR_ONLINE_E_OFFLINE.txt`. `Online/pc` deixa um PC no lugar de um dos consoles para testar
(Python 3, teclado ou controle de Xbox).

Super Mario Strikers is a trademark of Nintendo. This project is not affiliated with or endorsed by Nintendo.
