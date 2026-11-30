# Áudio do port de PC (new-coke/strikers), adaptado ao Xbox 360

Arquivos do código próprio do port de PC de Super Mario Strikers (`smstrikers-port/src/platform`), oferecidos pelo
autor sob **CC0 1.0** (ver `LICENSE-CC0.txt` e o README do projeto). Commit de origem em `SOURCE_COMMIT.txt`.

| Arquivo | Papel |
|---|---|
| `ai_ar.c` | AI (DMA de áudio), AR/ARQ (ARAM) no host |
| `musyx_aram.c` | ARAM do MusyX (`PortAram*`): amostras e buffers de stream |
| `audio_mix.cpp` | mixer de software no lugar do DSP do GameCube (`PortAudioMixRender`) |

Mudanças para o Xbox 360 marcadas com `XENON:`. O que não veio: `audio_out.cpp` (SDL; aqui é XAudio2, em
`Source/xenon/platform/xe_audio.cpp`) e `musyx_data.cpp` (só inverte os dados do MusyX para little-endian; o Xenon é
big-endian como o GameCube e lê os dados como estão no disco).
